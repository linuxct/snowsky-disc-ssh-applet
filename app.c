/* SPDX-License-Identifier: AGPL-3.0-or-later */
#include "panel.c"
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#define DIR "/usr/data/disc-ssh"
#define BOOT "/etc/init.d/S97disc-ssh"
#define KEYFILE "owner.pub"
extern const char server[], server_end[], service[];
/* OpenSSL 1.1 from the stock image; the Ingenic sysroot lacks its headers. */
extern int EVP_DecodeBlock(unsigned char *, const unsigned char *, int);
extern unsigned char *SHA256(const unsigned char *, size_t, unsigned char *);

/* Leave MainOS brightness alone. Only the button fallback needs GPIO. */
int __real_gpio_write(const char *, const char *);
int __wrap_gpio_write(const char *path, const char *value) {
    return strncmp(path, "/sys/class/gpio/", 16) ? -1 : __real_gpio_write(path, value);
}

struct public_key {
    char line[82];
    char fingerprint[65];
};

/* Accept one OpenSSH Ed25519 public key. Never copy options, comments or
 * additional lines. The bytes displayed are the bytes enrolled. */
static int read_key(const char *path, struct public_key *key) {
    int fd = open(path, O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) return -1;
    struct stat st;
    char line[2049];
    ssize_t n = -1;
    if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < (off_t)sizeof line)
        n = read(fd, line, sizeof line);
    close(fd);
    if (n < 80 || n != st.st_size || memchr(line, 0, n)) return -1;
    while (n && (line[n-1] == '\n' || line[n-1] == '\r')) --n;
    line[n] = 0;
    if (n < 80 || memcmp(line, "ssh-ed25519 ", 12) || strpbrk(line, "\r\n") ||
        (n > 80 && line[80] != ' ' && line[80] != '\t')) return -1;
    line[80] = 0;
    unsigned char blob[51], digest[32];
    if (strspn(line + 12, "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/") != 68 ||
        EVP_DecodeBlock(blob, (unsigned char *)line + 12, 68) != 51 ||
        memcmp(blob, "\0\0\0\013ssh-ed25519\0\0\0\040", 19)) return -1;
    if (!SHA256(blob, sizeof blob, digest)) return -1;
    for (size_t i = 0; i < sizeof digest; ++i) sprintf(key->fingerprint + i*2, "%02x", digest[i]);
    memcpy(key->line, line, 80);
    key->line[80] = '\n';
    key->line[81] = 0;
    return 0;
}

static int save(const char *name, const char *data, size_t size, mode_t mode) {
    int fd = open(name, O_CREAT | O_EXCL | O_WRONLY | O_CLOEXEC, mode);
    if (fd < 0) return -1;
    int ok = write(fd, data, size) == (ssize_t)size && !fsync(fd);
    return close(fd) || !ok ? -1 : 0;
}

static int run_child(const char *path, char *const argv[]) {
    pid_t pid = fork();
    if (pid < 0) return -1;
    if (!pid) {
        char *const env[] = { "PATH=/bin:/usr/bin:/sbin:/usr/sbin", NULL };
        execve(path, argv, env);
        _exit(127);
    }
    int status;
    while (waitpid(pid, &status, 0) < 0) if (errno != EINTR) return -1;
    return WIFEXITED(status) && WEXITSTATUS(status) == 0 ? 0 : -1;
}

static int control(char *action) {
    return run_child("/bin/sh", (char *[]){ "sh", "-c", (char *)service, "disc-ssh", action, NULL });
}

/* Publish the complete installation in one rename. The boot service ignores
 * staging directories, including after a power cut during key generation. */
static int install(const struct public_key *key) {
    char stage[] = "/usr/data/.disc-ssh.XXXXXX";
    if (!mkdtemp(stage)) return -1;
    if (chdir(stage)) { rmdir(stage); return -1; }
    if (save("dropbearmulti", server, server_end - server, 0700) ||
        save("authorized_keys", key->line, 81, 0600) ||
        run_child("./dropbearmulti", (char *[]){ "dropbearmulti", "dropbearkey", "-t", "ed25519", "-f", "host", NULL }) ||
        access("host.pub", R_OK) || save("enabled", "1\n", 2, 0600) || rename(stage, DIR)) {
        unlink("enabled"); unlink("host.pub"); unlink("host");
        unlink("authorized_keys"); unlink("dropbearmulti");
        rmdir(stage);
        return -1;
    }
    return 0;
}

enum action { INSTALL, START, OWNER, HOST, SETUP, CONNECT, REMOVE, QUIT };

struct menu {
    struct page page;
    enum action actions[ROWS];
};

static void add(struct menu *menu, enum action action, const char *name, enum row_icon glyph) {
    int i = menu->page.count++;
    menu->actions[i] = action;
    menu->page.row[i] = name;
    menu->page.icon[i] = glyph;
}

static struct menu home(int installed, int valid, int boot) {
    const char *status = !installed ? (valid ? "Ready to install" : "Owner key required") :
                         !valid ? "Invalid owner key" : boot ? "Installed · Starts on boot" :
                         "Installed · Manual start";
    struct menu menu = {.page = {.title = "Disc SSH", .message = status, .icon_column = 1}};
    if (valid) {
        if (installed) add(&menu, START, "Start SSH", SPL_ICON);
        else add(&menu, INSTALL, "Install SSH", INSTALL_ICON);
        add(&menu, OWNER, "Owner key", NO_ICON);
    } else add(&menu, SETUP, "Key setup", ADVANCED_ICON);
    if (installed) add(&menu, HOST, "Host key", NO_ICON);
    add(&menu, CONNECT, "How to connect", INFO_ICON);
    if (installed) add(&menu, REMOVE, "Remove SSH", CANCEL_ICON);
    add(&menu, QUIT, "Exit", BACK_ICON);
    return menu;
}

/* The two fingerprints represent different identities: the owner who
 * signs in, and the DISC that answers the connection. */
static void identity_icons(lv_event_t *event) {
    const struct menu *menu = lv_event_get_user_data(event);
    lv_obj_t *screen = lv_event_get_target(event);
    lv_draw_ctx_t *ctx = lv_event_get_draw_ctx(event);
    lv_draw_line_dsc_t pen;
    lv_draw_line_dsc_init(&pen);
    pen.width = 2;
    pen.round_start = pen.round_end = 1;
    lv_draw_arc_dsc_t arc;
    lv_draw_arc_dsc_init(&arc);
    arc.width = 2;
    arc.rounded = 1;
    for (unsigned i = 0; i < lv_obj_get_child_cnt(screen); ++i) {
        lv_obj_t *item = lv_obj_get_child(screen, i);
        int row = (intptr_t)lv_obj_get_event_user_data(item, select_row);
        if (!row || row >= menu->page.count) continue;
        enum action action = menu->actions[row];
        if (action != OWNER && action != HOST) continue;
        lv_area_t b;
        lv_obj_get_coords(item, &b);
        int x = b.x1 + 23, y = (b.y1 + b.y2) / 2;
        arc.color = pen.color = lv_color_hex(lv_obj_get_style_border_width(item, 0) ? AMBER : MUTED);
        if (action == OWNER) {
            lv_draw_arc(ctx, &arc, &(lv_point_t){x, y-4}, 5, 0, 360);
            lv_draw_arc(ctx, &arc, &(lv_point_t){x, y+10}, 9, 195, 345);
        } else {
            lv_draw_arc(ctx, &arc, &(lv_point_t){x-4, y-4}, 6, 0, 360);
            lv_draw_line(ctx, &pen, &(lv_point_t){x, y}, &(lv_point_t){x+8, y+8});
            lv_draw_line(ctx, &pen, &(lv_point_t){x+4, y+4}, &(lv_point_t){x+7, y+1});
            lv_draw_line(ctx, &pen, &(lv_point_t){x+8, y+8}, &(lv_point_t){x+10, y+6});
        }
    }
}

static struct page approval(enum action action, const struct public_key *owner, int boot) {
    const char *verb = action == INSTALL ? "Install SSH" : action == START ? "Start SSH" : "Remove SSH";
    struct page p = {.title = verb, .confirm = 1, .count = 2,
        .row = {"Cancel", verb}, .icon = {CANCEL_ICON, CHECK_ICON}};
    if (action == REMOVE) {
        p.message = "This stops SSH";
        p.warning = "Deletes the owner key\nand the host key";
    } else {
        p.message = boot ? "Owner key · Starts on boot" : "Owner key · Manual start";
        p.warning = "Root access on all networks";
        p.digest = owner->fingerprint;
    }
    return p;
}

/* A touch may focus a privileged operation but only a new physical PLAY
 * press confirms it. Timeout and lost input are never affirmative. */
static int choose_page(const struct page *p, int focus) {
    view_show(p, focus);
    platform_release();
    tick();
    uint32_t start = lv_tick_get();
    while (platform_ready()) {
        tick();
        if (lv_tick_elaps(start) >= 30000) return -1;
        enum key key = platform_poll();
        if (key == NAV_LOST || key == NAV_BACK) return -1;
        int tap = view_tapped();
        if (tap == SWIPE_NEXT) key = NAV_NEXT;
        if (tap == SWIPE_PREV) key = NAV_PREV;
        if (tap >= 0 && tap < p->count) {
            if (!p->confirm || tap == 0) return tap;
            focus = tap;
            platform_release();
        } else if (key == NAV_SELECT) return focus;
        else if (key == NAV_NEXT) focus = (focus + 1) % p->count;
        else if (key == NAV_PREV) focus = (focus + p->count - 1) % p->count;
        else continue;
        if (!p->confirm) start = lv_tick_get();
        view_show(p, focus);
    }
    return -1;
}

static int message(const char *title, const char *text, int error, int exit_app) {
    struct page p = {.title = title, .message = text, .error = error, .count = 1,
        .row = {exit_app ? "Exit" : "Back"}, .icon = {BACK_ICON}};
    return choose_page(&p, 0);
}

static int fingerprint(const struct public_key *key, int host, int started) {
    struct page p = {.title = started ? "SSH started" : host ? "Host key" : "Owner key",
        .message = host ? "Ed25519 · Host identity" : "Ed25519 · Authorized user",
        .warning = started ? "Root on port 2222" : NULL, .digest = key->fingerprint,
        .count = 1, .row = {started ? "Exit" : "Back"}, .icon = {BACK_ICON},
        .footer = started ? "Check Wi-Fi in player" : NULL};
    return choose_page(&p, 0);
}

static int finish(const char *title, const char *text, int error) {
    message(title, text, error, 1);
    return error;
}

static int apply(enum action action, const struct public_key *owner) {
    /* Run the service on the original thread: a signal mask inherited
     * from the installer's NAND worker would also affect Dropbear. */
    struct page working = {.title = "Disc SSH", .message = "Please wait",
        .detail = action == REMOVE ? "Removing SSH" : action == INSTALL ?
                  "Installing SSH and\ngenerating a host key" : "Starting SSH",
        .footer = "Do not power off"};
    view_show(&working, 0);
    if (!platform_ready()) return 1;
    if (action == REMOVE) {
        if (control("remove")) return finish("Remove failed", "Check the disc-ssh folder\nin user data.", 1);
        return finish("SSH removed", "SSH stopped.\nBoth keys were deleted.", 0);
    }
    if (action == INSTALL && install(owner))
        return finish("Install failed", "Check free space and write\naccess to user data.", 1);
    struct public_key key;
    if (read_key(DIR "/authorized_keys", &key) || strcmp(key.line, owner->line))
        return finish("Key changed", "Review the installed owner\nkey before starting SSH.", 1);
    if (access(DIR "/enabled", F_OK) || control("start"))
        return finish("Start failed", "SSH is installed. Check port\n2222 or remove and retry.", 1);
    if (read_key(DIR "/host.pub", &key))
        return finish("SSH started", "Cannot read the host key.", 1);
    fingerprint(&key, 1, 1);
    return 0;
}

static int navigate(void) {
    struct stat st;
    if (geteuid() || lstat("/usr/data", &st) || !S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 022))
        return finish("Cannot open", "Check root access and\nuser data permissions.", 1);
    int installed = !lstat(DIR, &st);
    if ((installed && (!S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 077))) ||
        (!installed && errno != ENOENT))
        return finish("Unsafe path", "Check the disc-ssh folder\nin user data.", 1);
    struct public_key owner;
    int valid = !read_key(installed ? DIR "/authorized_keys" : KEYFILE, &owner);
    int boot = access(BOOT, X_OK) == 0;
    struct menu menu = home(installed, valid, boot);
    int focus = 0;
    for (;;) {
        lv_obj_add_event_cb(lv_scr_act(), identity_icons, LV_EVENT_DRAW_POST, &menu);
        focus = choose_page(&menu.page, focus);
        lv_obj_remove_event_cb(lv_scr_act(), identity_icons);
        if (focus < 0) break;
        enum action action = menu.actions[focus];
        int choice;
        switch (action) {
        case QUIT: return 0;
        case OWNER: choice = fingerprint(&owner, 0, 0); break;
        case HOST: {
            struct public_key host;
            choice = read_key(DIR "/host.pub", &host) ?
                message("Host key", "Cannot read the host key.", 1, 0) : fingerprint(&host, 1, 0);
            break;
        }
        case SETUP:
            choice = message("Key setup", installed ?
                "Invalid installed key.\nRemove SSH, then reinstall\nwith your public key." :
                "Place one Ed25519 public\nkey in owner.pub beside\napp.json, then reopen.", installed, 0);
            break;
        case CONNECT:
            choice = message("Connect", "Connect DISC to Wi-Fi.\nUse its IP address:\nssh -p 2222 root@<IP>", 0, 0);
            break;
        case INSTALL: case START: case REMOVE: {
            struct page p = approval(action, &owner, boot);
            choice = choose_page(&p, 0);
            if (choice == 1) return apply(action, &owner);
            break;
        }
        default: return 1;
        }
        if (choice < 0) break;
    }
    return !platform_ready();
}

int main(int argc, char **argv) {
    int preview = argc == 2 && !strcmp(argv[1], "--preview");
    if (argc != 1 && !preview) return 1;
    umask(077);
    int status = 1;
    if (!panel_open(preview)) {
        if (preview) {
            struct public_key owner;
            int valid = !read_key(KEYFILE, &owner);
            int boot = access(BOOT, X_OK) == 0;
            struct page p = valid ? approval(INSTALL, &owner, boot) : home(0, 0, boot).page;
            status = panel_preview(&p);
        } else status = navigate();
    }
    panel_close();
    return status;
}
