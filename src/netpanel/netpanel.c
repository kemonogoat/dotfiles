/* dwm-netpanel: panel de Wi-Fi / Bluetooth para dwm.
 *
 * dwm lo lanza al hacer click en su icono de la barra y termina al cerrarse
 * (Esc, click fuera o click otra vez en el icono): no deja procesos en el fondo.
 *
 * Uso: dwm-netpanel wifi|bt X Y   (X = borde derecho, Y = borde superior)
 *
 * Wi-Fi: iwd (iwctl) + rfkill. Bluetooth: bluez (bluetoothctl) + rfkill +
 * `sudo -n systemctl start|stop bluetooth` (regla NOPASSWD en sudoers.d).
 * Las acciones largas (conectar, emparejar…) corren en un proceso hijo que
 * sigue aunque cierres el panel.
 */
#define _DEFAULT_SOURCE

#include <ctype.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <locale.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/Xft/Xft.h>
#include <cairo/cairo.h>
#include <cairo/cairo-xlib.h>
#define NP_PI 3.14159265358979323846

/* ---------------------------------------------------------------- apariencia */
static const char *fontname = "monospace:size=9";
static const char *colname[] = {
	"#080808", /* fondo        */
	"#c8e6c9", /* texto        */
	"#6f8a72", /* texto tenue  */
	"#a3d977", /* acento       */
	"#142B19", /* resaltado    */
	"#e57373", /* error        */
	"#2a3a2c", /* bordes       */
	"#ffffff", /* activo       */
};
enum { CBg, CFg, CDim, CAcc, CSel, CErr, CLine, CWhite, CLast };
#define PW      400   /* ancho del panel */
#define PAD     10
#define MAXLIST 8     /* filas visibles de la lista (rueda del ratón para el resto) */

/* -------------------------------------------------------------------- estado */
enum { MWifi, MBt };
typedef struct { char name[128]; char sec[16]; int bars, connected, known; } Net;
typedef struct { char mac[18]; char name[128]; int paired, connected, trusted, battery; } Dev;
typedef struct { char ifname[32]; unsigned long long rx, tx; double t; double drx, dtx; } Rate;

static int mode;
static Net nets[64]; static int nnets;
static Dev devs[64]; static int ndevs;
static char wifidev[32], wstate[32], wconn[128];
static int wrssi, wrxk, wtxk;           /* dBm, kbit/s */
static int radio, svc;                  /* antena encendida, bluetoothd corriendo */
static pid_t scanpid;                   /* bluetoothctl scan (solo BT) */
static int wifiscan_until;              /* segundos monotónicos (Wi-Fi) */
static char status[256]; static int status_err;
/* trabajos en paralelo: cada uno con su clave ("bt:MAC", "wifi:red", "switch"…) */
#define MAXWORK 8
typedef struct { pid_t pid; int fd; char buf[1024]; size_t len; char last[256]; char key[160]; } Work;
static Work wk[MAXWORK];
static int asking = -1; static char pass[128]; static size_t passlen;
static int scroll;
static Rate rates[8]; static int nrates;

/* X */
static Display *dpy; static int scr; static Window root, win;
static Pixmap pm; static XftDraw *xd; static XftFont *font;
static XftColor col[CLast]; static GC gc;
static cairo_surface_t *cs; static cairo_t *cr;
static int hwok;                        /* hay tarjeta Wi-Fi / adaptador Bluetooth */
static int W = PW, H = 100, winx, winy, anchorx, anchory;
static int fh, lh;                      /* alto de fuente / de línea */

/* zonas clicables */
enum { ANone, ASwitch, AScan, AConnect, ADisconnect, AForget, APassOk, APassCancel, ACancel };
typedef struct { int x, y, w, h, act, idx; } Hit;
static Hit hits[160]; static int nhits; static int hover = -1;
static int mx = -1, my = -1;

static char pidpath[256];

/* ------------------------------------------------------------- utilidades */
static double
now(void)
{
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return ts.tv_sec + ts.tv_nsec / 1e9;
}

static int
readfile(const char *path, char *buf, size_t n)
{
	FILE *f = fopen(path, "r");
	size_t l;
	if (!f) { buf[0] = 0; return -1; }
	l = fread(buf, 1, n - 1, f);
	fclose(f);
	buf[l] = 0;
	while (l && (buf[l - 1] == '\n' || buf[l - 1] == ' ')) buf[--l] = 0;
	return 0;
}

/* 1 bloqueado, 0 libre, -1 no existe */
static int
rfkill_blocked(const char *type)
{
	DIR *d = opendir("/sys/class/rfkill");
	struct dirent *e;
	char p[512], b[32];
	int r = -1;
	if (!d) return -1;
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') continue;
		snprintf(p, sizeof p, "/sys/class/rfkill/%s/type", e->d_name);
		if (readfile(p, b, sizeof b) || strcmp(b, type)) continue;
		if (r < 0) r = 0;
		snprintf(p, sizeof p, "/sys/class/rfkill/%s/soft", e->d_name);
		if (!readfile(p, b, sizeof b) && b[0] == '1') r = 1;
		snprintf(p, sizeof p, "/sys/class/rfkill/%s/hard", e->d_name);
		if (!readfile(p, b, sizeof b) && b[0] == '1') r = 1;
	}
	closedir(d);
	return r;
}

static int
proc_running(const char *comm)
{
	DIR *d = opendir("/proc");
	struct dirent *e;
	char p[300], b[64];
	int found = 0;
	if (!d) return 0;
	while (!found && (e = readdir(d))) {
		if (!isdigit((unsigned char)e->d_name[0])) continue;
		snprintf(p, sizeof p, "/proc/%s/comm", e->d_name);
		if (!readfile(p, b, sizeof b) && !strcmp(b, comm)) found = 1;
	}
	closedir(d);
	return found;
}

/* quita secuencias de color ANSI */
static void
strip_ansi(char *s)
{
	char *r = s, *w = s;
	while (*r) {
		if (*r == 0x1b && r[1] == '[') {
			r += 2;
			while (*r && !isalpha((unsigned char)*r)) r++;
			if (*r) r++;
		} else
			*w++ = *r++;
	}
	*w = 0;
}

/* ejecuta un comando fijo y devuelve su salida (malloc); NULL si falla */
static char *
cmdout(const char *cmd)
{
	FILE *p = popen(cmd, "r");
	char *buf = NULL;
	size_t len = 0, cap = 0, r;
	if (!p) return NULL;
	for (;;) {
		if (cap - len < 4096) {
			cap = cap ? cap * 2 : 8192;
			buf = realloc(buf, cap);
		}
		if (!(r = fread(buf + len, 1, cap - len - 1, p))) break;
		len += r;
	}
	pclose(p);
	if (buf) buf[len] = 0;
	return buf;
}

static char *
trim(char *s)
{
	char *e;
	while (*s == ' ' || *s == '\t') s++;
	e = s + strlen(s);
	while (e > s && (e[-1] == ' ' || e[-1] == '\t' || e[-1] == '\r')) *--e = 0;
	return s;
}

static int
validmac(const char *m)
{
	int i;
	if (strlen(m) != 17) return 0;
	for (i = 0; i < 17; i++)
		if (i % 3 == 2 ? m[i] != ':' : !isxdigit((unsigned char)m[i])) return 0;
	return 1;
}

static void
setstatus(int err, const char *fmt, ...)
{
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(status, sizeof status, fmt, ap);
	va_end(ap);
	status_err = err;
}

/* ------------------------------------------------------------ red: datos */
static int
iface_ip(const char *ifn, char *out, size_t n)
{
	struct ifaddrs *ifa, *i;
	out[0] = 0;
	if (getifaddrs(&ifa)) return -1;
	for (i = ifa; i; i = i->ifa_next)
		if (i->ifa_addr && i->ifa_addr->sa_family == AF_INET && !strcmp(i->ifa_name, ifn)) {
			inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, out, n);
			break;
		}
	freeifaddrs(ifa);
	return out[0] ? 0 : -1;
}

static Rate *
rate(const char *ifn)
{
	int i;
	char p[256], b[64];
	unsigned long long rx, tx;
	double t = now();
	Rate *r = NULL;
	for (i = 0; i < nrates; i++)
		if (!strcmp(rates[i].ifname, ifn)) r = &rates[i];
	if (!r) {
		if (nrates == 8) return NULL;
		r = &rates[nrates++];
		memset(r, 0, sizeof *r);
		snprintf(r->ifname, sizeof r->ifname, "%s", ifn);
		r->drx = r->dtx = -1;
	}
	snprintf(p, sizeof p, "/sys/class/net/%s/statistics/rx_bytes", ifn);
	readfile(p, b, sizeof b); rx = strtoull(b, NULL, 10);
	snprintf(p, sizeof p, "/sys/class/net/%s/statistics/tx_bytes", ifn);
	readfile(p, b, sizeof b); tx = strtoull(b, NULL, 10);
	if (r->t > 0 && t - r->t > 0.5) {
		r->drx = (rx - r->rx) / (t - r->t);
		r->dtx = (tx - r->tx) / (t - r->t);
	}
	if (r->t == 0 || t - r->t > 0.5) { r->rx = rx; r->tx = tx; r->t = t; }
	return r;
}

static void
fmtrate(double b, char *out, size_t n)
{
	if (b < 0) snprintf(out, n, "…");
	else if (b >= 1048576) snprintf(out, n, "%.1f MB/s", b / 1048576);
	else if (b >= 1024) snprintf(out, n, "%.0f KB/s", b / 1024);
	else snprintf(out, n, "%.0f B/s", b);
}

static void
find_wifidev(void)
{
	DIR *d = opendir("/sys/class/net");
	struct dirent *e;
	char p[300];
	struct stat st;
	wifidev[0] = 0;
	if (!d) return;
	while ((e = readdir(d)))
		if (e->d_name[0] != '.') {
			snprintf(p, sizeof p, "/sys/class/net/%s/wireless", e->d_name);
			if (!stat(p, &st)) { snprintf(wifidev, sizeof wifidev, "%s", e->d_name); break; }
		}
	closedir(d);
}

/* cuenta las estrellas "llenas": iwctl pinta en gris las vacías */
static int
count_bars(const char *raw)
{
	int n = 0;
	const char *s = raw;
	while (*s) {
		if (*s == 0x1b && (!strncmp(s, "\x1b[1;90m", 7) || !strncmp(s, "\x1b[90m", 5)))
			return n;
		if (*s == '*') n++;
		s++;
	}
	return n;
}

static void
load_wifi(void)
{
	char cmd[160], *out, *line, *save, *raw;
	int inlist = 0;

	find_wifidev();
	hwok = wifidev[0] != 0;
	radio = rfkill_blocked("wlan") == 0;
	nnets = 0; wstate[0] = wconn[0] = 0; wrssi = wrxk = wtxk = 0;
	if (!radio || !wifidev[0]) return;

	snprintf(cmd, sizeof cmd, "timeout 3 iwctl station %s show 2>/dev/null", wifidev);
	if ((out = cmdout(cmd))) {
		strip_ansi(out);
		for (line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
			char *l = trim(line);
			if (*l == '*') l = trim(l + 1);
			if (!strncmp(l, "State ", 6)) snprintf(wstate, sizeof wstate, "%s", trim(l + 6));
			else if (!strncmp(l, "Connected network ", 18)) snprintf(wconn, sizeof wconn, "%s", trim(l + 18));
			else if (!strncmp(l, "RSSI ", 5)) wrssi = atoi(trim(l + 5));
			else if (!strncmp(l, "RxBitrate ", 10)) wrxk = atoi(trim(l + 10));
			else if (!strncmp(l, "TxBitrate ", 10)) wtxk = atoi(trim(l + 10));
		}
		free(out);
	}

	snprintf(cmd, sizeof cmd, "timeout 3 iwctl station %s get-networks 2>/dev/null", wifidev);
	if ((out = cmdout(cmd))) {
		for (line = strtok_r(out, "\n", &save); line && nnets < 64; line = strtok_r(NULL, "\n", &save)) {
			char clean[512], *l, *tok[3], *p;
			int i;
			raw = line;
			snprintf(clean, sizeof clean, "%s", raw);
			strip_ansi(clean);
			l = trim(clean);
			if (!*l) continue;
			if (strstr(l, "Network name")) { inlist = 1; continue; }
			if (!inlist || l[0] == '-') continue;
			Net *n = &nets[nnets];
			memset(n, 0, sizeof *n);
			if (*l == '>') { n->connected = 1; l = trim(l + 1); }
			/* desde la derecha: señal, seguridad, nombre */
			for (i = 0; i < 2; i++) {
				p = strrchr(l, ' ');
				if (!p) break;
				tok[i] = p + 1;
				*p = 0;
				l = trim(l);
			}
			if (i < 2) continue;
			snprintf(n->sec, sizeof n->sec, "%s", tok[1]);
			snprintf(n->name, sizeof n->name, "%s", l);
			/* la señal es el último grupo de '*' de la línea sin limpiar */
			if ((p = strrchr(raw, '*'))) {
				while (p > raw && p[-1] != ' ') p--;
				n->bars = count_bars(p);
			}
			if (n->bars == 0 && strchr(tok[0], '*')) n->bars = 1;
			nnets++;
		}
		free(out);
	}

	if (nnets && (out = cmdout("timeout 3 iwctl known-networks list 2>/dev/null"))) {
		strip_ansi(out);
		for (line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
			char *l = trim(line);
			int i;
			for (i = 0; i < nnets; i++) {
				size_t k = strlen(nets[i].name);
				if (!strncmp(l, nets[i].name, k) && l[k] == ' ' && l[k + 1] == ' ')
					nets[i].known = 1;
			}
		}
		free(out);
	}
	for (int i = 0; i < nnets; i++)
		if (nets[i].connected) nets[i].known = 1;
}

static int
devcmp(const void *a, const void *b)
{
	const Dev *x = a, *y = b;
	if (x->connected != y->connected) return y->connected - x->connected;
	if (x->paired != y->paired) return y->paired - x->paired;
	return strcasecmp(x->name, y->name);
}

static void
load_bt(void)
{
	char *out, *line, *save;
	Dev *d = NULL;
	int hasname = 0;

	{
		struct stat st;
		hwok = !stat("/sys/class/bluetooth", &st) && rfkill_blocked("bluetooth") >= 0;
	}
	radio = rfkill_blocked("bluetooth") == 0;
	svc = proc_running("bluetoothd");
	ndevs = 0;
	if (!radio || !svc) return;
	out = cmdout("timeout 4 sh -c 'bluetoothctl devices | while read -r _ m _; do "
	             "bluetoothctl info \"$m\"; done' 2>/dev/null");
	if (!out) return;
	strip_ansi(out);
	for (line = strtok_r(out, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
		char *l = trim(line);
		if (!strncmp(l, "Device ", 7)) {
			if (d && (d->paired || hasname)) ndevs++;
			if (ndevs >= 64) { d = NULL; break; }
			d = &devs[ndevs];
			memset(d, 0, sizeof *d);
			d->battery = -1;
			hasname = 0;
			snprintf(d->mac, sizeof d->mac, "%.17s", l + 7);
			if (!validmac(d->mac)) d = NULL;
		} else if (d) {
			if (!strncmp(l, "Name: ", 6)) hasname = 1;
			else if (!strncmp(l, "Alias: ", 7)) snprintf(d->name, sizeof d->name, "%s", l + 7);
			else if (!strcmp(l, "Paired: yes")) d->paired = 1;
			else if (!strcmp(l, "Connected: yes")) d->connected = 1;
			else if (!strcmp(l, "Trusted: yes")) d->trusted = 1;
			else if (!strncmp(l, "Battery Percentage:", 19)) {
				char *p = strchr(l, '(');
				if (p) d->battery = atoi(p + 1);
			}
		}
	}
	if (d && (d->paired || hasname)) ndevs++;
	free(out);
	qsort(devs, ndevs, sizeof *devs, devcmp);
}

static void
reload(void)
{
	if (mode == MWifi) load_wifi(); else load_bt();
}

/* ---------------------------------------------------------- trabajos hijos */
static Work *
wfind(const char *key)
{
	int i;
	for (i = 0; i < MAXWORK; i++)
		if (wk[i].pid && !strcmp(wk[i].key, key)) return &wk[i];
	return NULL;
}

/* cancela trabajos: los de esa clave, o con ese prefijo si termina en '*' */
static void
killwork(const char *key)
{
	int i;
	size_t n = strlen(key);
	int pre = n && key[n - 1] == '*';
	for (i = 0; i < MAXWORK; i++) {
		if (!wk[i].pid) continue;
		if (pre ? !strncmp(wk[i].key, key, n - 1) : !strcmp(wk[i].key, key)) {
			kill(-wk[i].pid, SIGTERM);    /* todo su grupo (sh + bluetoothctl…) */
			snprintf(wk[i].key, sizeof wk[i].key, "~cancelado");
		}
	}
}

static void
readwork(Work *w)
{
	ssize_t r;
	char *nl;
	if (w->fd < 0) return;
	while ((r = read(w->fd, w->buf + w->len, sizeof w->buf - 1 - w->len)) > 0) {
		w->len += r;
		w->buf[w->len] = 0;
		while ((nl = strchr(w->buf, '\n'))) {
			*nl = 0;
			strip_ansi(w->buf);
			if (*trim(w->buf)) {
				snprintf(w->last, sizeof w->last, "%s", trim(w->buf));
				if (w->key[0] != '~') setstatus(0, "%s", w->last);
			}
			memmove(w->buf, nl + 1, w->len - (nl + 1 - w->buf) + 1);
			w->len -= nl + 1 - w->buf;
		}
		if (w->len >= sizeof w->buf - 1) w->len = 0;
	}
	if (r == 0) { close(w->fd); w->fd = -1; }
}

static void
reap(void)
{
	int st, i;
	pid_t p;
	while ((p = waitpid(-1, &st, WNOHANG)) > 0) {
		if (p == scanpid) scanpid = 0;
		for (i = 0; i < MAXWORK; i++) {
			Work *w = &wk[i];
			if (w->pid != p) continue;
			readwork(w);
			if (w->fd >= 0) { close(w->fd); w->fd = -1; }
			if (w->key[0] != '~') {
				int err = !(WIFEXITED(st) && WEXITSTATUS(st) == 0);
				if (w->last[0]) setstatus(err, "%s", w->last);
				else if (err) setstatus(1, "Algo falló");
			}
			w->pid = 0;
			reload();
		}
	}
}

/* lanza `sh -c script` con variables de entorno (pares nombre, valor, …, NULL) */
static void
startwork(const char *key, const char *script, ...)
{
	int fd[2], i;
	va_list ap;
	const char *k, *v;
	Work *w = NULL;

	if (wfind(key)) return;                      /* eso mismo ya está en marcha */
	for (i = 0; i < MAXWORK && !w; i++)
		if (!wk[i].pid && wk[i].fd < 0) w = &wk[i];
	if (!w) { setstatus(1, "Demasiadas acciones a la vez"); return; }
	if (pipe(fd)) return;
	memset(w, 0, sizeof *w);
	w->fd = -1;
	snprintf(w->key, sizeof w->key, "%s", key);
	if (!(w->pid = fork())) {
		setsid();                                /* grupo propio: se puede cancelar entero */
		signal(SIGPIPE, SIG_IGN);                /* que siga aunque cierres el panel */
		dup2(fd[1], 1); dup2(fd[1], 2);
		close(fd[0]); close(fd[1]);
		if (dpy) close(ConnectionNumber(dpy));
		va_start(ap, script);
		while ((k = va_arg(ap, const char *)) && (v = va_arg(ap, const char *)))
			setenv(k, v, 1);
		va_end(ap);
		execl("/bin/sh", "sh", "-c", script, (char *)NULL);
		_exit(127);
	}
	close(fd[1]);
	if (w->pid < 0) { w->pid = 0; close(fd[0]); return; }
	w->fd = fd[0];
	fcntl(w->fd, F_SETFL, O_NONBLOCK);
}

/* ---- guiones de acciones (los datos van por variables, nunca dentro del guion) */
static const char *BT_CONNECT =
	"say(){ echo \"$*\"; }\n"
	"info(){ timeout 3 bluetoothctl info \"$M\" 2>/dev/null; }\n"
	"exists(){ info | grep -q '^Device'; }\n"
	"paired(){ info | grep -q 'Paired: yes'; }\n"
	"connected(){ info | grep -q '^[[:space:]]*Connected: yes'; }\n"
	"audio(){ info | grep -q 'Audio Sink'; }\n"
	/* audio necesita la conexión clásica (BR/EDR), no basta con Bluetooth LE */
	"bredr(){ i=$(info); echo \"$i\" | grep -q 'BREDR.Connected' || return 0; echo \"$i\" | grep -q 'BREDR.Connected: yes'; }\n"
	"ok(){ connected && { ! audio || bredr; }; }\n"
	"trust(){ timeout 5 bluetoothctl trust \"$M\" >/dev/null 2>&1; }\n"
	"err(){ echo \"$1\" | sed 's/\\x1b\\[[0-9;]*m//g' | grep -oE '(Failed|Error)[^[]*' | tail -n1; }\n"
	"find_dev(){ say \"Buscando $N…\"; timeout 25 bluetoothctl --timeout 22 scan on >/dev/null 2>&1 & sp=$!; i=0\n"
	"  while [ $i -lt 40 ]; do exists && break; sleep 0.5; i=$((i+1)); done\n"
	"  kill $sp 2>/dev/null; wait $sp 2>/dev/null; exists; }\n"
	"pair(){ say \"Emparejando $N… (ponlo en modo emparejamiento)\"\n"
	"  exists || find_dev || { say \"No encuentro $N. ¿Está en modo emparejamiento?\"; exit 1; }\n"
	"  trust\n"
	"  out=$(timeout 40 bluetoothctl --agent NoInputNoOutput pair \"$M\" 2>&1)\n"
	"  paired || { say \"No se pudo emparejar $N: $(err \"$out\")\"; exit 1; }\n"
	"  trust; }\n"
	/* sin PipeWire/WirePlumber los audífonos rechazan el audio (Protocol not available) */
	"systemctl --user start pipewire wireplumber pipewire-pulse >/dev/null 2>&1\n"
	"say \"Conectando a $N…\"\n"
	"trust\n"                                    /* 1) trust, siempre lo primero */
	"exists || find_dev\n"
	"trust\n"
	"paired || pair\n"                           /* 2) pair si hace falta */
	"i=1; re=0\n"
	"while [ $i -le 3 ]; do\n"                   /* 3) connect */
	"  say \"Conectando a $N… (intento $i)\"\n"
	"  out=$(timeout 30 bluetoothctl connect \"$M\" 2>&1)\n"
	"  sleep 1; ok && { say \"Conectado a $N\"; exit 0; }\n"
	"  if audio && ! bredr; then\n"
	"    out=$(timeout 30 bluetoothctl connect \"$M\" 0000110b-0000-1000-8000-00805f9b34fb 2>&1)\n"
	"    sleep 1; ok && { say \"Conectado a $N\"; exit 0; }\n"
	"  fi\n"
	"  if echo \"$out\" | grep -q 'page-timeout'; then\n"
	"    say \"$N no responde. ¿Está conectado a tu celular u otro aparato? Desconéctalo de ahí o apágalo y préndelo.\"; exit 1\n"
	"  fi\n"
	"  if [ $re = 0 ] && echo \"$out\" | grep -qE 'key-missing|AuthenticationFailed|AuthenticationRejected'; then\n"
	"    re=1; say \"$N olvidó el emparejamiento: re-emparejando…\"\n"
	"    timeout 5 bluetoothctl remove \"$M\" >/dev/null 2>&1; pair; continue\n"
	"  fi\n"
	"  i=$((i+1)); sleep 2\n"
	"done\n"
	"say \"No se pudo conectar $N: $(err \"$out\")\"; exit 1\n";

static const char *BT_ON =
	"echo 'Encendiendo Bluetooth…'\n"
	"rfkill unblock bluetooth\n"
	"[ -d /sys/class/bluetooth ] || { echo 'No se detecta el adaptador Bluetooth'; exit 1; }\n"
	"sudo -n systemctl start bluetooth || { echo 'No pude iniciar bluetooth (sudo)'; exit 1; }\n"
	"i=0; while [ $i -lt 20 ] && ! timeout 1 bluetoothctl show >/dev/null 2>&1; do sleep 0.3; i=$((i+1)); done\n"
	"timeout 5 bluetoothctl power on >/dev/null 2>&1\n"
	"systemctl --user start pipewire wireplumber pipewire-pulse >/dev/null 2>&1\n"
	"echo 'Bluetooth encendido'\n";

static const char *BT_OFF =
	"echo 'Apagando Bluetooth…'\n"
	"sudo -n systemctl stop bluetooth\n"
	"rfkill block bluetooth\n"
	"echo 'Bluetooth apagado'\n";

static const char *WIFI_ON =
	"echo 'Encendiendo Wi-Fi…'\n"
	"rfkill unblock wlan\n"
	"sleep 1\n"
	"[ -n \"$IF\" ] && timeout 5 iwctl device \"$IF\" set-property Powered on >/dev/null 2>&1\n"
	"echo 'Wi-Fi encendido'\n";

static const char *WIFI_OFF =
	"echo 'Apagando Wi-Fi…'\n"
	"rfkill block wlan\n"
	"echo 'Wi-Fi apagado'\n";

static const char *WIFI_CONNECT =
	"echo \"Conectando a $N…\"\n"
	"if [ -n \"$P\" ]; then out=$(timeout 40 iwctl --passphrase \"$P\" station \"$IF\" connect \"$N\" 2>&1)\n"
	"else out=$(timeout 40 iwctl station \"$IF\" connect \"$N\" 2>&1); fi\n"
	"st=$?\n"
	"if [ $st = 0 ]; then echo \"Conectado a $N\"; exit 0; fi\n"
	"msg=$(echo \"$out\" | sed 's/\\x1b\\[[0-9;]*m//g' | grep -v '^ *$' | tail -n1)\n"
	"[ -n \"$P\" ] && echo \"No se pudo conectar. ¿Contraseña incorrecta? ($msg)\" || echo \"No se pudo conectar: $msg\"\n"
	"exit 1\n";

/* ---------------------------------------------------------------- dibujo */
static int
textw(const char *s)
{
	XGlyphInfo g;
	XftTextExtentsUtf8(dpy, font, (const FcChar8 *)s, strlen(s), &g);
	return g.xOff;
}

/* dibuja texto recortado con "…" si no cabe en maxw */
static void
text(int x, int y, int c, int maxw, const char *s)
{
	char buf[512];
	size_t n = strlen(s);
	snprintf(buf, sizeof buf, "%s", s);
	if (maxw > 0 && textw(buf) > maxw) {
		n = strlen(buf);
		while (n > 0) {
			do n--; while (n > 0 && (buf[n] & 0xC0) == 0x80);
			strcpy(buf + n, "…");
			if (textw(buf) <= maxw) break;
		}
	}
	XftDrawStringUtf8(xd, &col[c], font, x, y + font->ascent, (const FcChar8 *)buf, strlen(buf));
}

static void
rect(int x, int y, int w, int h, int c, int fill)
{
	XSetForeground(dpy, gc, col[c].pixel);
	if (fill) XFillRectangle(dpy, pm, gc, x, y, w, h);
	else XDrawRectangle(dpy, pm, gc, x, y, w - 1, h - 1);
}

static void
addhit(int x, int y, int w, int h, int act, int idx)
{
	if (nhits >= (int)(sizeof hits / sizeof *hits)) return;
	hits[nhits++] = (Hit){ x, y, w, h, act, idx };
}

static int
inside(int x, int y, int w, int h)
{
	return mx >= x && mx < x + w && my >= y && my < y + h;
}

/* botón alineado a la derecha que termina en `right`; devuelve su x */
static int
button(int right, int y, const char *label, int act, int idx)
{
	int w = textw(label) + 16, h = lh + 4, x = right - w;
	int hov = inside(x, y, w, h);
	rect(x, y, w, h, hov ? CSel : CBg, 1);
	rect(x, y, w, h, hov ? CAcc : CLine, 0);
	text(x + 8, y + 2, hov ? CAcc : CFg, 0, label);
	addhit(x, y, w, h, act, idx);
	return x;
}

static void
cairo_col(int c)
{
	XRenderColor *r = &col[c].color;
	cairo_set_source_rgb(cr, r->red / 65535.0, r->green / 65535.0, r->blue / 65535.0);
}

/* interruptor suavizado (antialias) con cairo */
static void
drawswitch(int right, int y, int on, int busy)
{
	double w = 36, h = 18, x = right - w, r = h / 2, k = h - 6;
	int c = !hwok ? CLine : busy ? CDim : on ? CWhite : CLine;

	cairo_new_path(cr);
	cairo_arc(cr, x + r, y + r, r, NP_PI / 2, 3 * NP_PI / 2);
	cairo_arc(cr, x + w - r, y + r, r, 3 * NP_PI / 2, NP_PI / 2);
	cairo_close_path(cr);
	cairo_col(c);
	cairo_fill(cr);
	cairo_new_path(cr);
	cairo_arc(cr, on ? x + w - r : x + r, y + r, k / 2, 0, 2 * NP_PI);
	cairo_col(on ? CBg : CFg);
	cairo_fill(cr);
	cairo_surface_flush(cs);
	if (hwok)
		addhit((int)x - 4, y - 4, (int)w + 8, (int)h + 8, ASwitch, 0);
}

static void
bars(int x, int y, int n)
{
	int i, bw = 3, gap = 2;
	for (i = 0; i < 4; i++) {
		int bh = 3 + i * 3;
		rect(x + i * (bw + gap), y + fh - bh, bw, bh, i < n ? CAcc : CLine, 1);
	}
}

static void
section(int *y, const char *t)
{
	text(PAD, *y, CDim, 0, t);
	*y += lh + 2;
}

static void
separator(int *y)
{
	rect(PAD, *y + 3, W - 2 * PAD, 1, CLine, 1);
	*y += 8;
}

static void
draw_conns(int *y)
{
	DIR *d = opendir("/sys/class/net");
	struct dirent *e;
	char p[300], b[64], ip[64], line[256], r1[32], r2[32];
	struct stat st;

	section(y, "CONEXIONES");
	if (d) {
		while ((e = readdir(d))) {
			int carrier, speed;
			Rate *r;
			if (e->d_name[0] == '.') continue;
			snprintf(p, sizeof p, "/sys/class/net/%s/device", e->d_name);
			if (stat(p, &st)) continue;
			snprintf(p, sizeof p, "/sys/class/net/%s/wireless", e->d_name);
			if (!stat(p, &st)) continue;
			snprintf(p, sizeof p, "/sys/class/net/%s/carrier", e->d_name);
			carrier = !readfile(p, b, sizeof b) && b[0] == '1';
			snprintf(line, sizeof line, "Ethernet (%s)", e->d_name);
			text(PAD, *y, CFg, 0, line);
			*y += lh;
			if (carrier) {
				snprintf(p, sizeof p, "/sys/class/net/%s/speed", e->d_name);
				speed = readfile(p, b, sizeof b) ? -1 : atoi(b);
				iface_ip(e->d_name, ip, sizeof ip);
				snprintf(line, sizeof line, "Conectado · %s", ip[0] ? ip : "sin IP");
				text(PAD + 8, *y, CDim, W - 2 * PAD, line);
				*y += lh;
				r = rate(e->d_name);
				fmtrate(r ? r->drx : -1, r1, sizeof r1);
				fmtrate(r ? r->dtx : -1, r2, sizeof r2);
				if (speed > 0) snprintf(line, sizeof line, "Enlace %d Mb/s · ↓ %s  ↑ %s", speed, r1, r2);
				else snprintf(line, sizeof line, "↓ %s  ↑ %s", r1, r2);
				text(PAD + 8, *y, CDim, W - 2 * PAD, line);
			} else
				text(PAD + 8, *y, CDim, 0, "Cable desconectado");
			*y += lh + 4;
		}
		closedir(d);
	}
	if (wifidev[0]) {
		snprintf(line, sizeof line, "Wi-Fi (%s)%s%s", wifidev, wconn[0] ? " · " : "", wconn);
		text(PAD, *y, CFg, W - 2 * PAD, line);
		*y += lh;
		if (!radio) text(PAD + 8, *y, CDim, 0, "Apagado");
		else if (!strcmp(wstate, "connected")) {
			Rate *r = rate(wifidev);
			iface_ip(wifidev, ip, sizeof ip);
			snprintf(line, sizeof line, "Conectado%s%s · %d dBm", ip[0] ? " · " : "", ip, wrssi);
			text(PAD + 8, *y, CDim, W - 2 * PAD, line);
			*y += lh;
			fmtrate(r ? r->drx : -1, r1, sizeof r1);
			fmtrate(r ? r->dtx : -1, r2, sizeof r2);
			snprintf(line, sizeof line, "Enlace ↓%d ↑%d Mb/s · ↓ %s  ↑ %s",
			         wrxk / 1000, wtxk / 1000, r1, r2);
			text(PAD + 8, *y, CDim, W - 2 * PAD, line);
		} else
			text(PAD + 8, *y, CDim, 0, wstate[0] && strcmp(wstate, "disconnected") ? "Conectando…" : "Desconectado");
		*y += lh + 4;
	}
}

static void
draw(void)
{
	int y = PAD, i, x, shown, total, newh;
	char line[256];

	nhits = 0;
	/* fondo (alto generoso; luego se ajusta la ventana) */
	rect(0, 0, W, 2000, CBg, 1);

	text(PAD, y + 1, CAcc, 0, mode == MWifi ? "Wi-Fi" : "Bluetooth");
	drawswitch(W - PAD, y, radio, wfind("switch") != NULL);
	y += lh + 8;

	if (status[0]) {
		text(PAD, y, status_err ? CErr : CDim, W - 2 * PAD, status);
		y += lh + 2;
	}
	separator(&y);

	if (mode == MWifi) {
		draw_conns(&y);
		separator(&y);
		section(&y, "REDES WI-FI");
		total = nnets;
	} else {
		if (!hwok) ;
		else if (!radio) { text(PAD, y, CDim, 0, "Apagado. Activa el interruptor para usarlo."); y += lh; }
		else if (!svc) { text(PAD, y, CDim, 0, "Iniciando el servicio…"); y += lh; }
		total = ndevs;
	}

	if (scroll > total - MAXLIST) scroll = total - MAXLIST;
	if (scroll < 0) scroll = 0;
	shown = 0;
	if (!hwok) {
		text(PAD, y, CErr, W - 2 * PAD, mode == MWifi ? "No se detecta la tarjeta Wi-Fi." :
		     "No se detecta el adaptador Bluetooth.");
		y += lh;
		text(PAD, y, CDim, W - 2 * PAD, "Apaga el PC del todo y vuelve a encenderlo.");
		y += lh + 4;
	} else if (mode == MWifi && !radio) {
		text(PAD, y, CDim, 0, "Apagado. Activa el interruptor para usarlo.");
		y += lh + 4;
	}
	if (hwok && radio && total == 0 && (mode == MWifi || svc)) {
		text(PAD, y, CDim, 0, mode == MWifi ? "No hay redes. Pulsa Buscar." : "Sin dispositivos. Pulsa Buscar.");
		y += lh + 4;
	}
	for (i = scroll; i < total && shown < MAXLIST; i++, shown++) {
		int rowy = y, right = W - PAD, bx;
		const char *name, *sub;
		int bold;
		char subbuf[160];
		if (mode == MWifi) {
			Net *n = &nets[i];
			name = n->name; bold = n->connected;
			snprintf(subbuf, sizeof subbuf, "%s · %s",
			         n->connected ? "Conectado" : n->known ? "Guardada" :
			         strcmp(n->sec, "open") ? "Protegida" : "Abierta", n->sec);
			sub = subbuf;
			if (n->known) right = button(right, rowy + 2, "x", AForget, i) - 6;
			bx = button(right, rowy + 2, n->connected ? "Desconectar" : "Conectar",
			            n->connected ? ADisconnect : AConnect, i);
			bars(PAD, rowy + 4, n->bars);
			text(PAD + 26, rowy, bold ? CAcc : CFg, bx - PAD - 34, name);
			text(PAD + 26, rowy + lh, CDim, bx - PAD - 34, sub);
		} else {
			Dev *d = &devs[i];
			char key[40];
			Work *w;
			snprintf(key, sizeof key, "bt:%s", d->mac);
			w = wfind(key);
			name = d->name[0] ? d->name : d->mac; bold = d->connected;
			if (w)
				snprintf(subbuf, sizeof subbuf, "%s", w->last[0] ? w->last : "Trabajando…");
			else if (d->connected && d->battery >= 0)
				snprintf(subbuf, sizeof subbuf, "Conectado · batería %d%%", d->battery);
			else
				snprintf(subbuf, sizeof subbuf, "%s", d->connected ? "Conectado" : d->paired ? "Emparejado" : "Nuevo");
			sub = subbuf;
			if (d->paired || d->trusted) right = button(right, rowy + 2, "x", AForget, i) - 6;
			bx = w ? button(right, rowy + 2, "Cancelar", ACancel, i) :
			     button(right, rowy + 2, d->connected ? "Desconectar" : "Conectar",
			            d->connected ? ADisconnect : AConnect, i);
			text(PAD, rowy, bold ? CAcc : CFg, bx - PAD - 8, name);
			text(PAD, rowy + lh, CDim, bx - PAD - 8, sub);
		}
		y += 2 * lh + 6;
		if (asking == i && mode == MWifi) {
			int bw, ex = PAD, ew;
			char masked[400] = "";
			size_t k;
			bw = button(W - PAD, y, "Cancelar", APassCancel, i);
			bw = button(bw - 6, y, "OK", APassOk, i);
			ew = bw - 6 - ex;
			rect(ex, y, ew, lh + 4, CSel, 1);
			rect(ex, y, ew, lh + 4, CAcc, 0);
			for (k = 0; k < passlen && strlen(masked) < sizeof masked - 4; k++) strcat(masked, "•");
			snprintf(line, sizeof line, "%s%s", passlen ? masked : "", "_");
			text(ex + 6, y + 2, passlen ? CFg : CDim, ew - 12, passlen ? line : "Contraseña…_");
			y += lh + 10;
		}
		(void)line;
	}
	if (total > MAXLIST) {
		snprintf(line, sizeof line, "%d–%d de %d  (rueda para ver más)", scroll + 1, scroll + shown, total);
		text(PAD, y, CDim, 0, line);
		y += lh + 2;
	}

	separator(&y);
	x = W - PAD;
	if ((mode == MBt && scanpid) || (mode == MWifi && now() < wifiscan_until))
		text(x - textw("Buscando…"), y + 2, CDim, 0, "Buscando…");
	else if (hwok && radio && (mode == MWifi || svc))
		button(x, y, "Buscar", AScan, 0);
	y += lh + 4 + PAD;

	/* borde */
	newh = y;
	rect(0, 0, W, newh, CLine, 0);
	if (newh != H) {
		H = newh;
		winy = anchory;
		if (winy + H > DisplayHeight(dpy, scr)) winy = DisplayHeight(dpy, scr) - H;
		XMoveResizeWindow(dpy, win, winx, winy, W, H);
	}
	XCopyArea(dpy, pm, win, gc, 0, 0, W, H, 0, 0);
	XFlush(dpy);
}

/* --------------------------------------------------------------- acciones */
static void
act(int a, int i)
{
	switch (a) {
	case ASwitch:
		/* apagar: cancela todo lo que esté en marcha y apaga ya */
		if (radio) {
			killwork("*");
			if (scanpid) kill(scanpid, SIGTERM);
		}
		if (mode == MWifi) startwork("switch", radio ? WIFI_OFF : WIFI_ON, "IF", wifidev, NULL);
		else startwork("switch", radio ? BT_OFF : BT_ON, NULL);
		break;
	case AScan:
		if (mode == MWifi) {
			char cmd[96];
			snprintf(cmd, sizeof cmd, "timeout 5 iwctl station %s scan >/dev/null 2>&1", wifidev);
			if (system(cmd) != 0) setstatus(1, "No se pudo buscar");
			wifiscan_until = now() + 4;
		} else if (!scanpid) {
			if (!(scanpid = fork())) {
				int nul = open("/dev/null", O_RDWR);
				dup2(nul, 0); dup2(nul, 1); dup2(nul, 2);
				close(ConnectionNumber(dpy));
				execlp("bluetoothctl", "bluetoothctl", "--timeout", "25", "scan", "on", (char *)NULL);
				_exit(127);
			}
			if (scanpid < 0) scanpid = 0;
		}
		break;
	case AConnect:
		if (mode == MWifi) {
			Net *n = &nets[i];
			if (strcmp(n->sec, "open") && !n->known) {
				asking = i; passlen = 0; pass[0] = 0;
				status[0] = 0;
			} else
				startwork("wifi:connect", WIFI_CONNECT, "IF", wifidev, "N", n->name, "P", "", NULL);
		} else {
			char key[40];
			snprintf(key, sizeof key, "bt:%s", devs[i].mac);
			startwork(key, BT_CONNECT, "M", devs[i].mac, "N", devs[i].name[0] ? devs[i].name : devs[i].mac, NULL);
		}
		break;
	case ADisconnect:
		if (mode == MWifi)
			startwork("wifi:disconnect", "echo 'Desconectando…'; iwctl station \"$IF\" disconnect && echo 'Desconectado'",
			          "IF", wifidev, NULL);
		else
		{
			char key[40];
			snprintf(key, sizeof key, "bt:%s", devs[i].mac);
			startwork(key, "echo \"Desconectando $N…\"; timeout 10 bluetoothctl disconnect \"$M\" >/dev/null 2>&1; echo 'Desconectado'",
			          "M", devs[i].mac, "N", devs[i].name, NULL);
		}
		break;
	case AForget:
		if (mode == MWifi)
			startwork("wifi:forget", "iwctl known-networks \"$N\" forget && echo \"Red olvidada: $N\"", "N", nets[i].name, NULL);
		else {
			char key[40];
			/* olvidar cancela lo que se esté haciendo con ese dispositivo */
			snprintf(key, sizeof key, "bt:%s", devs[i].mac);
			killwork(key);
			snprintf(key, sizeof key, "rm:%s", devs[i].mac);
			startwork(key, "timeout 5 bluetoothctl disconnect \"$M\" >/dev/null 2>&1; "
			          "timeout 5 bluetoothctl remove \"$M\" >/dev/null 2>&1; echo \"Olvidado: $N\"",
			          "M", devs[i].mac, "N", devs[i].name, NULL);
		}
		break;
	case APassOk:
		if (asking < 0) break;
		if (passlen < 8) { setstatus(1, "La contraseña debe tener al menos 8 caracteres"); break; }
		pass[passlen] = 0;
		startwork("wifi:connect", WIFI_CONNECT, "IF", wifidev, "N", nets[asking].name, "P", pass, NULL);
		memset(pass, 0, sizeof pass); passlen = 0; asking = -1;
		break;
	case ACancel:
		if (mode == MBt) {
			char key[40];
			snprintf(key, sizeof key, "bt:%s", devs[i].mac);
			killwork(key);
			setstatus(0, "Cancelado");
		}
		break;
	case APassCancel:
		memset(pass, 0, sizeof pass); passlen = 0; asking = -1;
		break;
	}
}

/* ------------------------------------------------------------------ main */
static void
quit(int code)
{
	if (scanpid) kill(scanpid, SIGTERM);
	memset(pass, 0, sizeof pass);
	unlink(pidpath);
	if (dpy) {
		XUngrabKeyboard(dpy, CurrentTime);
		XUngrabPointer(dpy, CurrentTime);
		XCloseDisplay(dpy);
	}
	exit(code);
}

static void
grab(void)
{
	int i;
	for (i = 0; i < 200; i++) {
		if (XGrabKeyboard(dpy, win, True, GrabModeAsync, GrabModeAsync, CurrentTime) == GrabSuccess)
			break;
		usleep(5000);
	}
	for (i = 0; i < 200; i++) {
		if (XGrabPointer(dpy, win, True, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
		                 GrabModeAsync, GrabModeAsync, None, None, CurrentTime) == GrabSuccess)
			break;
		usleep(5000);
	}
}

/* un solo panel a la vez: si hay otro abierto, se cierra y salimos (toggle) */
static void
single_instance(void)
{
	const char *rd = getenv("XDG_RUNTIME_DIR");
	char b[32];
	pid_t old;
	FILE *f;
	snprintf(pidpath, sizeof pidpath, "%s/dwm-netpanel.pid", rd ? rd : "/tmp");
	if (!readfile(pidpath, b, sizeof b) && (old = atoi(b)) > 0 && !kill(old, 0)) {
		char p[64], comm[64];
		snprintf(p, sizeof p, "/proc/%d/comm", old);
		if (!readfile(p, comm, sizeof comm) && !strncmp(comm, "dwm-netpanel", 12)) {
			kill(old, SIGTERM);
			exit(0);
		}
	}
	if ((f = fopen(pidpath, "w"))) { fprintf(f, "%d\n", getpid()); fclose(f); }
}

static void
onsig(int s)
{
	(void)s;
	unlink(pidpath);
	_exit(0);
}

int
main(int argc, char *argv[])
{
	XSetWindowAttributes wa;
	XEvent ev;
	int i, xfd;
	double lastload, lastdraw;

	if (argc < 2 || (strcmp(argv[1], "wifi") && strcmp(argv[1], "bt"))) {
		fprintf(stderr, "uso: dwm-netpanel wifi|bt [x y]\n");
		return 1;
	}
	mode = !strcmp(argv[1], "wifi") ? MWifi : MBt;
	for (i = 0; i < MAXWORK; i++) wk[i].fd = -1;
	setlocale(LC_CTYPE, "");
	single_instance();
	signal(SIGTERM, onsig);
	signal(SIGINT, onsig);

	if (!(dpy = XOpenDisplay(NULL))) { fprintf(stderr, "no hay display\n"); quit(1); }
	scr = DefaultScreen(dpy);
	root = RootWindow(dpy, scr);
	if (!(font = XftFontOpenName(dpy, scr, fontname))) quit(1);
	fh = font->ascent + font->descent;
	lh = fh + 2;
	for (i = 0; i < CLast; i++)
		XftColorAllocName(dpy, DefaultVisual(dpy, scr), DefaultColormap(dpy, scr), colname[i], &col[i]);

	anchorx = argc > 2 ? atoi(argv[2]) : DisplayWidth(dpy, scr) - 4;
	anchory = argc > 3 ? atoi(argv[3]) : 20;
	winx = anchorx - W;
	if (winx + W > DisplayWidth(dpy, scr) - 2) winx = DisplayWidth(dpy, scr) - W - 2;
	if (winx < 2) winx = 2;
	winy = anchory;

	reload();
	/* Bluetooth encendido pero sin servicio (p. ej. recién iniciada la sesión): arrancarlo */
	if (mode == MBt && hwok && radio && !svc) startwork("switch", BT_ON, NULL);

	wa.override_redirect = True;
	wa.background_pixel = col[CBg].pixel;
	wa.event_mask = ExposureMask | KeyPressMask | ButtonPressMask | PointerMotionMask | LeaveWindowMask;
	win = XCreateWindow(dpy, root, winx, winy, W, H, 0, CopyFromParent, CopyFromParent,
	                    CopyFromParent, CWOverrideRedirect | CWBackPixel | CWEventMask, &wa);
	XStoreName(dpy, win, "dwm-netpanel");
	pm = XCreatePixmap(dpy, win, W, 2000, DefaultDepth(dpy, scr));
	gc = XCreateGC(dpy, pm, 0, NULL);
	xd = XftDrawCreate(dpy, pm, DefaultVisual(dpy, scr), DefaultColormap(dpy, scr));
	cs = cairo_xlib_surface_create(dpy, pm, DefaultVisual(dpy, scr), W, 2000);
	cr = cairo_create(cs);
	XMapRaised(dpy, win);
	grab();
	draw();

	xfd = ConnectionNumber(dpy);
	lastload = lastdraw = now();
	for (;;) {
		fd_set fds;
		struct timeval tv = { 0, 250000 };
		int redraw = 0;

		while (XPending(dpy)) {
			XNextEvent(dpy, &ev);
			switch (ev.type) {
			case Expose:
				if (ev.xexpose.count == 0) XCopyArea(dpy, pm, win, gc, 0, 0, W, H, 0, 0);
				break;
			case MotionNotify: {
				int h = -1;
				mx = ev.xmotion.x; my = ev.xmotion.y;
				for (i = 0; i < nhits; i++)
					if (inside(hits[i].x, hits[i].y, hits[i].w, hits[i].h)) h = i;
				if (h != hover) { hover = h; redraw = 1; }
				break;
			}
			case ButtonPress: {
				int bx = ev.xbutton.x, by = ev.xbutton.y;
				if (ev.xbutton.window != win || bx < 0 || by < 0 || bx >= W || by >= H)
					quit(0);
				if (ev.xbutton.button == Button4) { scroll--; redraw = 1; break; }
				if (ev.xbutton.button == Button5) { scroll++; redraw = 1; break; }
				if (ev.xbutton.button != Button1) break;
				for (i = 0; i < nhits; i++)
					if (bx >= hits[i].x && bx < hits[i].x + hits[i].w &&
					    by >= hits[i].y && by < hits[i].y + hits[i].h) {
						act(hits[i].act, hits[i].idx);
						redraw = 1;
						break;
					}
				break;
			}
			case KeyPress: {
				char buf[32];
				KeySym ks;
				int n = XLookupString(&ev.xkey, buf, sizeof buf, &ks, NULL);
				if (ks == XK_Escape) {
					if (asking >= 0) { act(APassCancel, asking); redraw = 1; }
					else quit(0);
				} else if (asking >= 0) {
					if (ks == XK_Return || ks == XK_KP_Enter) act(APassOk, asking);
					else if (ks == XK_BackSpace) { if (passlen) pass[--passlen] = 0; }
					else if (n > 0 && (unsigned char)buf[0] >= 0x20 && passlen + n < sizeof pass - 1) {
						memcpy(pass + passlen, buf, n);
						passlen += n;
					}
					redraw = 1;
				}
				break;
			}
			}
		}
		if (redraw) draw();

		FD_ZERO(&fds);
		FD_SET(xfd, &fds);
		{
			int maxfd = xfd, k;
			for (k = 0; k < MAXWORK; k++)
				if (wk[k].fd >= 0) { FD_SET(wk[k].fd, &fds); if (wk[k].fd > maxfd) maxfd = wk[k].fd; }
			select(maxfd + 1, &fds, NULL, NULL, &tv);
			for (k = 0; k < MAXWORK; k++)
				if (wk[k].fd >= 0 && FD_ISSET(wk[k].fd, &fds)) { readwork(&wk[k]); redraw = 1; }
		}
		reap();
		if (redraw) draw();
		if (now() - lastload >= 3 && asking < 0) { reload(); lastload = now(); draw(); }
		else if (now() - lastdraw >= 1) { draw(); lastdraw = now(); }
	}
}
