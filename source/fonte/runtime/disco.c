/* Leitor de DVD: le setores da ISO e procura arquivos no sistema ISO9660. */
#include <stdio.h>
#include "sistema.h"
static FILE *iso;
static u32 le32(const u8 *p) { return p[0] | p[1] << 8 | p[2] << 16 | (u32)p[3] << 24; }

int disc_open(const char *path) { iso = fopen(path, "rb"); return iso != 0; }
int disc_read(u32 lsn, void *dst, u32 sectors) {
    if (!iso || fseek(iso, (long)lsn * 2048, SEEK_SET)) return 0;
    return fread(dst, 2048, sectors, iso) == sectors;
}
static int same(const char *a, const u8 *b, u32 n) {
    u32 i;
    for (i = 0; i < n; i++) { char x = a[i], y = (char)b[i]; if (x >= 'a' && x <= 'z') x -= 32; if (y >= 'a' && y <= 'z') y -= 32; if (x != y) return 0; }
    return 1;
}
/* path no formato do jogo: \PASTA\ARQUIVO.EXT;1 */
int disc_find(const char *path, u32 *lsn, u32 *size) {
    static u8 s[2048]; u32 dir, left;
    if (!disc_read(16, s, 1) || memcmp(s + 1, "CD001", 5)) return 0;
    dir = le32(s + 158); left = le32(s + 166);
    for (;;) {
        u32 n = 0, i = 0, last, found = 0;
        while (*path == '\\' || *path == '/') path++;
        while (path[n] && path[n] != '\\' && path[n] != '/') n++;
        last = !path[n]; if (!n) return 0;
        for (; left && !found; dir++, left = left > 2048 ? left - 2048 : 0) {
            if (!disc_read(dir, s, 1)) return 0;
            for (i = 0; i < 2048 && s[i]; i += s[i]) {
                u32 len = s[i + 32], cut = len;
                if (len > 2 && s[i + 33 + len - 2] == ';' && (n < 2 || path[n - 2] != ';')) cut = len - 2;
                if (cut == n && (u32)!(s[i + 25] & 2) == last && same(path, s + i + 33, n)) { found = 1; break; }
            }
            if (found) break;
        }
        if (!found) return 0;
        dir = le32(s + i + 2); left = le32(s + i + 10); path += n;
        if (last) { *lsn = dir; *size = left; return 1; }
    }
}
