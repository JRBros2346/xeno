#include<stdbool.h>
#include<stdlib.h>
#include<time.h>
#include<stdio.h>
#include<unistd.h>
#include<string.h>
#include<math.h>
#include<termios.h>
#include<stdarg.h>
#include<sys/select.h>
#include<sys/ioctl.h>

#define FRAME_MS 50

#include"header.h"

static float player[3] = { 1.5f, 14.5f, 0.0f };
static char buffer[65536] = {};
static size_t buflen = 0;
static char* error = NULL;
static struct termios original_mode;
static unsigned char* screen = NULL;
static int screen_size = 0;
static int screen_width = 0;
static int screen_height = 0;
static int term_width = 0;
static int term_height = 0;

bool win(int x, int y);
char* died(int i);

#define MIN(a, b) ( (a) < (b) ? (a) : (b) )

void buffer_flush() {
    if (buflen > 0) {
        write(STDOUT_FILENO, buffer, buflen);
        buflen = 0;
    }
}
void buffer_write(const char* fmt, ...) {
    char str[4096];
    va_list args;
    va_start(args, fmt);
    int len = vsnprintf(str, sizeof(str), fmt, args);
    va_end(args);
    if (len < 0) return;
    if ((size_t)(buflen + len) >= sizeof(buffer)) {
        buffer_flush();
    }
    if ((size_t)len > sizeof(buffer)) {
        write(STDOUT_FILENO, str, len);
    } else {
        memcpy(buffer + buflen, str, len);
        buflen += len;
    }
}


void enable_raw_mode() {
    int fd = STDIN_FILENO;
    struct termios raw;
    struct termios old;
    if (tcgetattr(fd, &raw) == -1) {
        error = "enable_raw_mode: tcgetattr";
        return;
    }
    old = raw;
    cfmakeraw(&raw);
    if (tcsetattr(fd, TCSANOW, &raw) == -1) {
        error = "enable_raw_mode: tcsetattr";
        return;
    }
    original_mode = old;
}

void disable_raw_mode() {
    int fd = STDIN_FILENO;
    if (tcsetattr(fd, TCSANOW, &original_mode) == -1) {
        error = "disabele_raw_mode: tcsetattr";
        return;
    }
}

bool poll_input() {
    fd_set readfds;
    struct timeval tv = { 0, 0 };
    FD_ZERO(&readfds);
    FD_SET(STDIN_FILENO, &readfds);
    int res = select(STDIN_FILENO + 1, &readfds, NULL, NULL, &tv);
    if (res == -1) {
        error = "poll_input: select";
        return false;
    }
    return res > 0;
}

int read_input() {
    char c;
    if (read(STDIN_FILENO, &c, 1) != 1) return 0;

    if (c == '\033') {
        // Use a file descriptor set and a timeout to check for more input
        fd_set readfds;
        struct timeval tv = { 0, 0 }; // Zero timeout - check immediately
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);

        // Check if there are more characters available to read right away
        if (select(STDIN_FILENO + 1, &readfds, NULL, NULL, &tv) > 0) {
            // More characters are available, so it's likely an escape sequence
            char seq[2];
            if (read(STDIN_FILENO, &seq[0], 1) != 1) return 0;
            if (seq[0] == '[') {
                if (read(STDIN_FILENO, &seq[1], 1) != 1) return 0;
                switch (seq[1]) {
                    case 'A': return 1; // Up
                    case 'B': return 2; // Down
                    case 'C': return 3; // Right
                    case 'D': return 4; // Left
                    default: return -1;
                }
            }
        }
        // If no more characters were available, it was just an ESC key press
        return -1; // Quit
    }

    return 0; // No recognized input
}

bool suffocate() {
    int tx = player[0];
    int ty = player[1];
    if (tx < 0 || tx >= 16 || ty < 0 || ty >= 16) {
        return false;
    }
    int bit = ty * 16 + tx;
    if (ty < 8) {
        return ((MAP[0] >> (127 - bit)) & 1) != 0;
    } else {
        return ((MAP[1] >> (255 - bit)) & 1) != 0;
    }
}

bool handle_input() {
    if (poll_input()) {
        float old[2] = {player[0], player[1]};
        switch (read_input()) {
            case 1: // Up
                player[0] = player[0] + cos(player[2]) * 0.5f;
                player[1] = player[1] + sin(player[2]) * 0.5f;
                if (suffocate()) {
                    player[0] = old[0];
                    player[1] = old[1];
                }
                break;
            case 2: // Down
                player[0] = player[0] - cos(player[2]) * 0.5f;
                player[1] = player[1] - sin(player[2]) * 0.5f;
                if (suffocate()) {
                    player[0] = old[0];
                    player[1] = old[1];
                }
                break;
            case 3: // Right
                player[2] += 0.1f; // Move right
                break;
            case 4: // Left
                player[2] -= 0.1f; // Move left
                break;
            case 0: // No input
                break;
            case -1: // exit
                return false;
                break;
            default:
                error = "handle_input: read_input";
                return false;
        }
    }
    return true; // Keep running for now
}

void terminal_size() {
    struct winsize w;
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &w) == -1) {
        error = "terminal_size: ioctl";
        return;
    }
    term_width = w.ws_col;
    term_height = w.ws_row;
}

#include"died.h"

void death_screen() {
    buffer_write("\033[2J\033[31m");
    for (int i=0; i<DIED_HEIGHT; i++) {
        int row = (term_height - DIED_HEIGHT) / 2 + 1 + i;
        buffer_write("\033[%d;%dH%s", row, (term_width - DIED_WIDTH) / 2 + 1, died(i));
    }
    buffer_flush();
}

#include"win.h"

void sixel() {
    // Allocate a buffer to hold raw (uncompressed) sixel data for one band.
    // It stores one character per column for each of the 256 possible colors.
    char *sixel_band_data = malloc(256 * screen_width);
    if (!sixel_band_data) {
        error = "sixel: malloc";
        return;
    }

    bool color_is_present[256];
    
    buffer_write(SIXEL_HEADER);
    
    for (size_t band = 0; band < screen_height; band += 6) {
        size_t bheight = (band + 6 <= screen_height ? 6 : screen_height - band);
        memset(color_is_present, false, sizeof(color_is_present));
        
        // --- SINGLE PASS OVER THE BAND ---
        // Iterate through each column once and calculate the sixel data for all
        // colors in that column simultaneously.
        for (size_t x = 0; x < screen_width; ++x) {
            unsigned masks[256] = {0};
            // Gather the 6-pixel vertical slice into masks for each color
            for (size_t bit = 0; bit < bheight; ++bit) {
                size_t y = band + bit;
                unsigned c = screen[y * screen_width + x];
                masks[c] |= (1u << bit);
                color_is_present[c] = true;
            }
            // Store the resulting sixel character for each color at this column
            for (int c = 0; c < 256; ++c) {
                sixel_band_data[c * screen_width + x] = (char)(masks[c] + 0x3F);
            }
        }

        // --- RLE ENCODING AND OUTPUT ---
        // Iterate through our pre-calculated data, apply RLE, and write to the buffer.
        for (int c = 0; c < 256; ++c) {
            if (!color_is_present[c]) {
                continue;
            }

            buffer_write("$#%u", c);
            int cnt = 0;
            char prev = 0;
            char *color_row = &sixel_band_data[c * screen_width];
            
            for (size_t x = 0; x < screen_width; ++x) {
                char p = color_row[x];
                if (cnt > 0 && p == prev) {
                    ++cnt;
                } else {
                    // Flush the previous run of characters.
                    // Only use RLE for runs of 4+, as it's not shorter for 1-3.
                    if (cnt > 3) {
                        buffer_write("!%d%c", cnt, prev);
                    } else if (cnt > 0) {
                        for(int i = 0; i < cnt; ++i) buffer_write("%c", prev);
                    }
                    prev = p;
                    cnt = 1;
                }
            }
            // Write the final run of characters after the loop finishes.
            if (cnt > 3) {
                buffer_write("!%d%c", cnt, prev);
            } else if (cnt > 0) {
                for(int i = 0; i < cnt; ++i) buffer_write("%c", prev);
            }
        }
        buffer_write("-");
    }
    
    buffer_write(SIXEL_FOOTER);
    buffer_write("\0338");
    buffer_flush();
    free(sixel_band_data);
}

void victory() {
    #include"victory.h"
    screen_width = VWIDTH;
    screen_height = VHEIGHT;
    if (screen_size < VWIDTH * VHEIGHT) {
        if(screen) free(screen);
        screen_size = VWIDTH * VHEIGHT;
        screen = (unsigned char*)malloc(screen_size);
        if (!screen) {
            error = "cast_rays: malloc";
            return;
        }
    }
    memcpy(screen, victory, VWIDTH * VHEIGHT);
    sixel();
}

void cast_rays() {
    screen_width = term_width * 6;
    screen_height = term_height * 12;

    // --- Screen buffer allocation/re-allocation ---
    // This logic remains the same.
    if (screen_size < screen_width * screen_height) {
        if(screen) free(screen);
        screen_size = screen_width * screen_height;
        screen = (unsigned char*)malloc(screen_size);
        if (!screen) {
            error = "cast_rays: malloc";
            return;
        }
    }
    // Set a default ceiling color.
    memset(screen, 16, screen_size);

    // --- Raycasting setup ---
    float fov = 3.14159f / 3.0f;
    unsigned rays = screen_width;
    float px = player[0];
    float py = player[1];
    float pa = player[2];

    for (size_t col = 0; col < rays; col++) {
        float ray_angle = pa - fov / 2.0f + fov * col / rays;
        float ray_x = cosf(ray_angle);
        float ray_y = sinf(ray_angle);

        // --- DDA (Digital Differential Analysis) setup ---
        int map_x = (int)px;
        int map_y = (int)py;

        float delta_x = (ray_x == 0) ? 1e30 : fabsf(1.0f / ray_x);
        float delta_y = (ray_y == 0) ? 1e30 : fabsf(1.0f / ray_y);

        int step_x;
        int step_y;
        float side_x;
        float side_y;

        if (ray_x < 0) {
            step_x = -1;
            side_x = (px - map_x) * delta_x;
        } else {
            step_x = 1;
            side_x = (map_x + 1.0f - px) * delta_x;
        }
        if (ray_y < 0) {
            step_y = -1;
            side_y = (py - map_y) * delta_y;
        } else {
            step_y = 1;
            side_y = (map_y + 1.0f - py) * delta_y;
        }

        bool hit = false;
        int side = 0;
        float dist = 0.0f;
        float wall_x = 0.0f; // This will be the texture's x-coordinate

        // --- DDA Loop ---
        for (int i = 0; i < 64; i++) {
            if (side_x < side_y) {
                side_x += delta_x;
                map_x += step_x;
                side = 0;
            } else {
                side_y += delta_y;
                map_y += step_y;
                side = 1;
            }
            if (map_x < 0 || map_x >= 16 || map_y < 0 || map_y >= 16) {
                break;
            }
            int bit = map_y * 16 + map_x;
            bool wall = (((map_y < 8 ? MAP[0] : MAP[1]) >> ((map_y < 8 ? 127 : 255) - bit)) & 1) != 0;

            if (wall) {
                hit = true;
                if (side == 0) {
                    dist = (map_x - px + (1.0f - step_x) / 2.0f) / ray_x;
                    wall_x = py + dist * ray_y;
                } else {
                    dist = (map_y - py + (1.0f - step_y) / 2.0f) / ray_y;
                    wall_x = px + dist * ray_x;
                }
                wall_x -= floorf(wall_x);
                break; // Exit loop on first wall hit
            }
        }

        // --- Drawing the vertical slice ---
        unsigned wall_height = 0;
        if (hit) {
            // Correct for fisheye distortion
            float corrected = dist * cosf(pa - ray_angle);
            wall_height = (corrected > 0) ? (unsigned)((float)screen_height / corrected) : screen_height;
            wall_height = MIN(wall_height, screen_height);
        }

        unsigned start = (screen_height / 2) - (wall_height / 2);
        unsigned end = (screen_height / 2) + (wall_height / 2);

        for (unsigned y = 0; y < screen_height; y++) {
            unsigned idx = y * screen_width + col;
            if (y >= start && y < end && hit) {
                // --- FIX 1: Correctly calculate tex_y with floating point division ---
                unsigned tex_y = (unsigned)((((float)(y - start) / (float)wall_height) * 16.0f)) & 15;

                // --- FIX 2: Correctly calculate tex_x and flip if necessary ---
                unsigned tex_x = (unsigned)(wall_x * 16.0f) & 15;
                if ((side == 0 && ray_x > 0) || (side == 1 && ray_y < 0)) {
                    tex_x = 15 - tex_x; // Flip texture for right and down-facing walls
                }
                
                // --- FIX 3: Use tex_x & 15 for color lookup, not tex_x & 5 ---
                unsigned color = (unsigned)((WALL[tex_y] >> (8 * (15 - (tex_x & 15)))) & 0xFF);
                screen[idx] = color;

            } else if (y >= end) {
                // Floor color
                screen[idx] = 231;
            }
            // The ceiling color is already set by the initial memset.
        }
    }

    sixel();
}

void render_frame() {
    terminal_size();
    if (suffocate()) {
        death_screen();
        return;
    }
    if (win((int)player[0], (int)player[1])) {
        victory();
        return;
    }
    cast_rays();
    buffer_flush();
}

int main() {
    bool running = true;
    enable_raw_mode();
    if (error) {
        running = false;
    }
    buffer_write("\033[?1049h\033[?25l\0337");
    while (running) {
        clock_t t0 = clock();
        if (!handle_input()) break;
        render_frame();
        if (error) break;
        clock_t t1 = clock();
        double dt = (double)(t1 - t0) * 1000.0 / CLOCKS_PER_SEC;
        if (dt < FRAME_MS) {
            usleep((useconds_t)(FRAME_MS - dt) * 1000);
        }
    }
    buffer_write("\033[?25h\033[?1049l");
    buffer_flush();
    disable_raw_mode();
    if (error) {
        buffer_write(error);
        buffer_flush();
        return 999;
    } else {
        return 0;
    }
}