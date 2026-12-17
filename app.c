#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include "disc_hw.h"
#include "display.h"

#define DIR "/usr/data/disc-ssh"
#define BOOT "/etc/init.d/S97disc-ssh"
#define KEYFILE "owner.pub"
extern const char server[], server_end[], service[];
/* OpenSSL 1.1 from the stock image; the Ingenic sysroot lacks its headers. */
extern int EVP_DecodeBlock(unsigned char *, const unsigned char *, int);
extern unsigned char *SHA256(const unsigned char *, size_t, unsigned char *);

enum { WHITE = 0xf3f7fa, GRAY = 0x98b2ca, MINT = 0x6eebbd, GOLD = 0xffc674 };
struct key {
    char line[82];
    char fingerprint[21];
};

/* Accept one OpenSSH Ed25519 public key. Never copy options, comments or
 * additional lines. The bytes displayed are the bytes enrolled. */
static int read_key(const char *path, struct key *key) {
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
    SHA256(blob, sizeof blob, digest);
    for (int i = 0; i < 10; ++i) sprintf(key->fingerprint + i*2, "%02X", digest[i]);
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

static int run(const char *path, char *const argv[]) {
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
    return run("/bin/sh", (char *[]){ "sh", "-c", (char *)service, "disc-ssh", action, NULL });
}

/* Publish the complete installation in one rename. The boot service ignores
 * staging directories, including after a power cut during key generation. */
static int install(const struct key *key) {
    char stage[] = "/usr/data/.disc-ssh.XXXXXX";
    if (!mkdtemp(stage)) return -1;
    if (chdir(stage)) { rmdir(stage); return -1; }
    if (save("dropbearmulti", server, server_end - server, 0700) ||
        save("authorized_keys", key->line, 81, 0600) ||
        run("./dropbearmulti", (char *[]){ "dropbearmulti", "dropbearkey", "-t", "ed25519", "-f", "host", NULL }) ||
        access("host.pub", R_OK) || save("enabled", "1\n", 2, 0600) || rename(stage, DIR)) {
        unlink("enabled"); unlink("host.pub"); unlink("host");
        unlink("authorized_keys"); unlink("dropbearmulti");
        rmdir(stage);
        return -1;
    }
    return 0;
}

static void frame(const char *title, const char *line1, const char *line2,
                  const char *line3, const char *action, const char *hint) {
    screen_clear();
    screen_text(180, 51, 3, GOLD, title);
    screen_text(180, 101, 2, WHITE, line1);
    screen_text(180, 136, 2, WHITE, line2);
    screen_text(180, 171, 2, GRAY, line3);
    screen_text(180, 222, 2, MINT, action);
    screen_text(180, 268, 2, GRAY, hint);
}

static void warning(int installed, int boot, const struct key *key) {
    frame("Root access", "SSH on all networks", boot ? "Starts on every boot" : "Manual after reboot",
          key->fingerprint, installed ? "Play: start SSH" : "Play: install SSH",
          installed ? "Vol down: remove" : "Volume: cancel");
}

static int button(int keys) {
    if (screen_show(1)) return 0;
    for (int i = 0; i < 600; ++i) {
        unsigned code;
        int value;
        usleep(50000);
        if (disc_hw_keys_read(keys, &code, &value) == 1 && value == 1)
            return disc_hw_key_from_code(code);
    }
    return 0;
}

static int result(const char *title, const char *line1, const char *line2, int error) {
    frame(title, line1, line2, "", "Returning to player", "");
    if (!screen_show(1)) sleep(6);
    return error;
}

int main(int argc, char **argv) {
    struct key key;
    if (argc == 2 && !strcmp(argv[1], "--preview")) {
        if (read_key(KEYFILE, &key)) return 1;
        warning(0, access(BOOT, X_OK) == 0, &key);
        return screen_preview();
    }
    if (argc != 1) return 1;
    umask(077);
    struct stat st;
    if (geteuid() || lstat("/usr/data", &st) || !S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 022))
        return result("Cannot install", "Check root access", "and userdata mode", 1);
    int installed = !lstat(DIR, &st);
    if ((installed && (!S_ISDIR(st.st_mode) || st.st_uid || (st.st_mode & 077))) ||
        (!installed && errno != ENOENT)) return result("Unsafe path", "Check disc-ssh folder", "", 1);
    int valid = !read_key(installed ? DIR "/authorized_keys" : KEYFILE, &key);
    if (!installed && !valid) return result("Need a key", "Add owner.pub beside", "app.json. Ed25519 only", 1);
    int keys = disc_hw_keys_open();
    if (keys < 0) return result("No buttons", "Cannot confirm", "Nothing changed", 1);
    int boot = access(BOOT, X_OK) == 0;
    if (valid) warning(installed, boot, &key);
    else frame("Invalid key", "Remove and reinstall", "", "", "Vol down: remove", "Play: cancel");
    int choice = button(keys);
    if (installed && choice == DISC_KEY_VOLUME_DOWN) {
        frame("Remove SSH", "Stop SSH and delete", "both installed keys", "", "Play: confirm removal", "Volume: cancel");
        if (button(keys) != DISC_KEY_PLAY) return 0;
        close(keys);
        if (control("remove")) return result("Remove failed", "Check disc-ssh folder", "", 1);
        return result("SSH removed", "Boot start disabled", "Keys deleted", 0);
    }
    if (!valid || choice != DISC_KEY_PLAY) return 0;
    frame("Confirm SSH", "This key grants full", "control of your DISC", key.fingerprint,
          "Vol up: accept", "Play: cancel");
    if (button(keys) != DISC_KEY_VOLUME_UP) return 0;
    close(keys);
    if (!installed && install(&key)) return result("Install failed", "Check userdata space", "and write access", 1);
    if (access(DIR "/enabled", F_OK) || control("start"))
        return result("Start failed", "Installed. Check 2222", "or remove and retry", 1);
    if (read_key(DIR "/host.pub", &key)) return result("SSH started", "Cannot read host ID", "", 1);
    frame("SSH started", "Root on port 2222", "Host SHA256 prefix", key.fingerprint,
          "Check WiFi in player", "Play: return");
    keys = disc_hw_keys_open();
    if (keys >= 0) button(keys);
    return 0;
}
