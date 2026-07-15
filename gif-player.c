#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/ioctl.h>
#include <linux/fb.h>
#include <signal.h>
#include <sys/time.h>
#include "gifdec.h"

#define CUSTOM_LCD_IOCTL 0x40044C02
#define RGB565(r, g, b) (uint16_t)((((r) & 0x1F) << 11) | (((g) & 0x3F) << 5) | ((b) & 0x1F))

static volatile sig_atomic_t keep_running = 1;

void handle_sigint(int sig) {
    (void)sig;
    keep_running = 0;
}

void render_frame_direct(unsigned char *fbp, gd_GIF *gif, int fb_w, int fb_h, int *src_x_table, int *src_y_table) {
    uint16_t *dest = (uint16_t *)fbp;
    int has_transparency = gif->gce.transparency;
    int trans_index = gif->gce.tindex;

    for (int y = 0; y < fb_h; y++) {
        int src_y = src_y_table[y];
        int src_y_offset = src_y * gif->width;
        uint16_t *dest_row = dest + y * fb_w;
        int in_y_rect = (src_y >= gif->fy && src_y < gif->fy + gif->fh);

        for (int x = 0; x < fb_w; x++) {
            int src_x = src_x_table[x];
            uint8_t *color;

            if (in_y_rect && src_x >= gif->fx && src_x < gif->fx + gif->fw) {
                uint8_t index = gif->frame[src_y_offset + src_x];
                if (has_transparency && index == trans_index) {
                    color = &gif->canvas[(src_y_offset + src_x) * 3];
                } else {
                    color = &gif->palette->colors[index * 3];
                }
            } else {
                color = &gif->canvas[(src_y_offset + src_x) * 3];
            }

            uint8_t r = color[0] >> 3;
            uint8_t g = color[1] >> 2;
            uint8_t b = color[2] >> 3;
            uint16_t raw_pixel = RGB565(r, g, b);

            // Byte swapping for ZTE MMI LCD
            unsigned char *dest_bytes = (unsigned char *)(dest_row + x);
            dest_bytes[0] = raw_pixel >> 8;
            dest_bytes[1] = raw_pixel & 0xFF;
        }
    }
}

int main(int argc, char *argv[]) {
    signal(SIGINT, handle_sigint);
    signal(SIGTERM, handle_sigint);

    if (argc < 2) {
        printf("Usage: %s <gif_file>\n", argv[0]);
        return -1;
    }

    gd_GIF *gif = gd_open_gif(argv[1]);
    if (!gif) {
        printf("Error: failed to open or parse GIF file\n");
        return -1;
    }
    printf("GIF opened: %dx%d\n", gif->width, gif->height);

    int fb_fd = open("/dev/fb0", O_RDWR);
    if (fb_fd < 0) {
        perror("Error opening /dev/fb0");
        gd_close_gif(gif);
        return -1;
    }

    // Try to wake/init LCD and set brightness
    int wake = 1;
    ioctl(fb_fd, 0x40044C02, &wake);
    int brightness = 255;
    ioctl(fb_fd, 0x40044C03, &brightness);

    struct fb_var_screeninfo vinfo;
    if (ioctl(fb_fd, FBIOGET_VSCREENINFO, &vinfo) < 0) {
        perror("Error reading fb_info");
        close(fb_fd);
        gd_close_gif(gif);
        return -1;
    }

    long screensize = vinfo.xres * vinfo.yres * (vinfo.bits_per_pixel / 8);
    unsigned char *fbp = (unsigned char *)mmap(NULL, screensize, PROT_READ | PROT_WRITE, MAP_SHARED, fb_fd, 0);
    if (fbp == MAP_FAILED) {
        perror("mmap failed");
        close(fb_fd);
        gd_close_gif(gif);
        return -1;
    }

    // Backup original framebuffer content
    unsigned char *backup_buf = malloc(screensize);
    if (backup_buf) {
        memcpy(backup_buf, fbp, screensize);
    } else {
        perror("Warning: failed to allocate backup buffer");
    }

    // Precalculate lookup tables for scaling (Nearest Neighbor) to avoid divisions in loop
    int *src_x_table = malloc(vinfo.xres * sizeof(int));
    int *src_y_table = malloc(vinfo.yres * sizeof(int));
    if (!src_x_table || !src_y_table) {
        perror("malloc lookup tables failed");
        if (src_x_table) free(src_x_table);
        if (src_y_table) free(src_y_table);
        if (backup_buf) free(backup_buf);
        munmap(fbp, screensize);
        close(fb_fd);
        gd_close_gif(gif);
        return -1;
    }

    for (int x = 0; x < (int)vinfo.xres; x++) {
        src_x_table[x] = x * gif->width / vinfo.xres;
        if (src_x_table[x] >= gif->width) src_x_table[x] = gif->width - 1;
    }
    for (int y = 0; y < (int)vinfo.yres; y++) {
        src_y_table[y] = y * gif->height / vinfo.yres;
        if (src_y_table[y] >= gif->height) src_y_table[y] = gif->height - 1;
    }

    printf("Playing GIF... Press Ctrl+C to exit.\n");
    int frames_decoded = 0;

    while (keep_running) {
        struct timeval start_time, end_time;
        gettimeofday(&start_time, NULL);

        int ret = gd_get_frame(gif);
        if (ret <= 0) {
            if (frames_decoded > 0) {
                // Loop playback: rewind and reset count
                gd_rewind(gif);
                frames_decoded = 0;
                continue;
            } else {
                fprintf(stderr, "Error decoding frame or file read error\n");
                break;
            }
        }
        frames_decoded++;

        // Render directly from 8-bit frame/canvas to 16-bit framebuffer (skips 500x500 RGB canvas overhead)
        render_frame_direct(fbp, gif, vinfo.xres, vinfo.yres, src_x_table, src_y_table);

        if (write(fb_fd, fbp, screensize) < 0) {
            // Ignore write errors to silence warnings
        }

        gettimeofday(&end_time, NULL);

        // Calculate elapsed time in milliseconds
        long elapsed_ms = (end_time.tv_sec - start_time.tv_sec) * 1000 + 
                          (end_time.tv_usec - start_time.tv_usec) / 1000;

        // frame delay in ms. Default 100ms if not specified.
        int delay = gif->gce.delay ? gif->gce.delay * 10 : 100;

        long sleep_ms = delay - elapsed_ms;
        if (sleep_ms > delay) {
            sleep_ms = delay;
        }
        if (sleep_ms > 0) {
            usleep(sleep_ms * 1000);
        }
    }

    // Restore original framebuffer content
    if (backup_buf) {
        printf("Restoring original screen...\n");
        memcpy(fbp, backup_buf, screensize);
        if (write(fb_fd, fbp, screensize) < 0) {
            // Ignore write errors
        }
        free(backup_buf);
    }

    free(src_x_table);
    free(src_y_table);
    munmap(fbp, screensize);
    close(fb_fd);
    gd_close_gif(gif);
    return 0;
}
