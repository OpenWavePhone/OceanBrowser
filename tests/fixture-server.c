/* fixture-server.c: web pages for trying the browser, on this computer's 127.0.0.1. A QEMU phone finds them at 10.0.2.2.
     fixture-server downloads [PORT]   downloads and cookies, on port 8897. /observations tells which pages were asked for, and the
                                       names of the cookies that came along. It never tells what is in them.
     fixture-server FOLDER [PORT]      the folder of engine-fixture.sh, on port 8899
   cc -o fixture-server fixture-server.c $(pkg-config --cflags --libs gio-2.0) */
#include <gio/gio.h>
#include <string.h>

/* A blue square of 24 x 24 pixels */
static const char picture[] = "iVBORw0KGgoAAAANSUhEUgAAABgAAAAYCAIAAABvFaqvAAAAHklEQVR4nGNg2HGROmjUoFGDRg0aNWjUoFGDBt4g"
                              "AKzIdG5pmmqQAAAAAElFTkSuQmCC";
static const char page[] =
    "<!doctype html><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Ocean Download Fixture</title><style>body{font:24px sans-serif}a{display:block;padding:12px}</style>"
    "<h1>Native transfer fixture</h1><a href='/auth'>Authenticated file</a>"
    "<a href='/file'>Ordinary file</a><a href='/unknown'>Unknown length</a>"
    "<a href='/slow'>Slow transfer</a><a href='/broken'>Interrupted transfer</a>"
    "<img style='width:200px;height:100px' src='/picture.png'><p>Archive marker: Ocean-archive-fixture</p>";
/* Asks for a page with the names of the cookies that JavaScript sees. Those with HttpOnly must be missing. */
static const char script[] =
    "<script>fetch('/js-observed/' + document.cookie.split(';').map(c=>c.split('=')[0].trim()).join(','))</script>";
static const char *const cookies[] = {"persistent=fixture; Max-Age=3600; Path=/; SameSite=Lax", "session=fixture; Path=/",
    "http_only=fixture; Max-Age=3600; Path=/; HttpOnly", "scoped=fixture; Max-Age=3600; Path=/scoped",
    "expired=fixture; Max-Age=0; Path=/", "secure=fixture; Max-Age=3600; Path=/; Secure",
    "wrong_domain=fixture; Max-Age=3600; Path=/; Domain=unrelated.example"};

static const char *folder;
static GMutex lock;
static GString *observations;

/* A length below 0 isn't told to the browser. MORE has other header lines. */
static void begin(GOutputStream *out, const char *status, const char *type, gssize length, const char *more)
{
    GString *text = g_string_new(NULL);
    g_string_append_printf(text, "HTTP/1.0 %s\r\nContent-Type: %s\r\n%s", status, type, more);
    if (length >= 0) g_string_append_printf(text, "Content-Length: %" G_GSSIZE_FORMAT "\r\n", length);
    g_string_append(text, "\r\n");
    g_output_stream_write_all(out, text->str, text->len, NULL, NULL, NULL);
    g_string_free(text, TRUE);
}

static void reply(GOutputStream *out, const char *status, const char *type, const void *data, gsize size)
{
    begin(out, status, type, (gssize)size, "");
    g_output_stream_write_all(out, data, size, NULL, NULL, NULL);
}

static void attachment(GOutputStream *out, const char *name, gboolean known)
{
    static const char line[] = "Ocean authenticated native download\n";
    char *more = g_strdup_printf("Content-Disposition: attachment; filename=\"%s\"\r\n", name);
    begin(out, "200 OK", "application/octet-stream", known ? (gssize)(1024 * strlen(line)) : -1, more);
    for (int i = 0; i < 1024; i++) g_output_stream_write_all(out, line, strlen(line), NULL, NULL, NULL);
    g_free(more);
}

/* 4 MB in 64 parts, with a short wait after each. It stops after PARTS of them. */
static void slowly(GOutputStream *out, int parts)
{
    static char part[65536];
    memset(part, 'x', sizeof(part));
    begin(out, "200 OK", "application/octet-stream", 64 * sizeof(part), "Content-Disposition: attachment; filename=\"slow.bin\"\r\n");
    while (parts-- > 0 && g_output_stream_write_all(out, part, sizeof(part), NULL, NULL, NULL)) g_usleep(150000);
}

static void append_json(GString *to, const char *text)
{
    g_string_append_c(to, '"');
    for (const guchar *c = (const guchar *)text; *c; c++) {
        if (*c < 0x20 || *c > 0x7e || *c == '"' || *c == '\\') g_string_append_printf(to, "\\u%04x", *c);
        else g_string_append_c(to, (char)*c);
    }
    g_string_append_c(to, '"');
}

static gint by_name(gconstpointer one, gconstpointer other) { return strcmp(*(char *const *)one, *(char *const *)other); }

static GPtrArray *cookie_names(const char *header)
{
    GPtrArray *names = g_ptr_array_new_with_free_func(g_free);
    char **parts = g_strsplit(header, ";", -1);
    for (char **part = parts; *part; part++) {
        char *equals = strchr(*part, '=');
        if (equals) g_ptr_array_add(names, g_strstrip(g_strndup(*part, (gsize)(equals - *part))));
    }
    g_strfreev(parts);
    g_ptr_array_sort(names, by_name);
    return names;
}

static void observe(const char *path, GPtrArray *names)
{
    g_mutex_lock(&lock);
    g_string_append(observations, observations->len ? ", {\"path\": " : "{\"path\": ");
    append_json(observations, path);
    g_string_append(observations, ", \"cookies\": [");
    for (guint i = 0; i < names->len; i++) {
        if (i) g_string_append(observations, ", ");
        append_json(observations, names->pdata[i]);
    }
    g_string_append(observations, "]}");
    g_mutex_unlock(&lock);
}

static void downloads(GOutputStream *out, const char *path, const char *cookie_header)
{
    if (!strcmp(path, "/observations")) {
        g_mutex_lock(&lock);
        char *text = g_strdup_printf("[%s]", observations->str);
        g_mutex_unlock(&lock);
        reply(out, "200 OK", "application/json", text, strlen(text));
        g_free(text);
        return;
    }
    GPtrArray *names = cookie_names(cookie_header);
    observe(path, names);
    gboolean private = !strcmp(path, "/private-set");
    if (private || !strcmp(path, "/set")) {
        GString *more = g_string_new(NULL);
        for (gsize i = 0; i < G_N_ELEMENTS(cookies); i++)
            g_string_append_printf(more, "Set-Cookie: %s%s\r\n", private ? "private_" : "", cookies[i]);
        begin(out, "200 OK", "text/html", -1, more->str);
        g_output_stream_write_all(out, page, strlen(page), NULL, NULL, NULL);
        g_string_free(more, TRUE);
    } else if (!strcmp(path, "/auth")) {
        if (g_ptr_array_find_with_equal_func(names, "persistent", g_str_equal, NULL)
            && g_ptr_array_find_with_equal_func(names, "http_only", g_str_equal, NULL)) attachment(out, "report.bin", TRUE);
        else reply(out, "403 Forbidden", "text/plain", "Authentication required", 23);
    } else if (!strcmp(path, "/file")) attachment(out, "report.bin", TRUE);
    else if (!strcmp(path, "/unknown")) attachment(out, "unknown.bin", FALSE);
    else if (!strcmp(path, "/slow")) slowly(out, 64);
    else if (!strcmp(path, "/broken")) slowly(out, 2);
    else if (!strcmp(path, "/error")) reply(out, "500 Internal Server Error", "text/plain", "Server failure", 14);
    else if (!strcmp(path, "/picture.png")) {
        gsize size;
        guchar *data = g_base64_decode(picture, &size);
        reply(out, "200 OK", "image/png", data, size);
        g_free(data);
    } else {
        char *text = g_strconcat(page, strcmp(path, "/js") ? "" : script, NULL);
        reply(out, "200 OK", "text/html", text, strlen(text));
        g_free(text);
    }
    g_ptr_array_unref(names);
}

/* phase.txt in the folder says which part of the page /launch opens, so a phone can go through them one at a time. */
static void launch(GOutputStream *out)
{
    static const char *const phases[] = {"images", "video", "mse", "rtc", "all", NULL};
    char *file = g_build_filename(folder, "phase.txt", NULL), *phase = NULL;
    if (!g_file_get_contents(file, &phase, NULL, NULL)) phase = g_strdup("all");
    if (g_strv_contains(phases, g_strstrip(phase))) {
        char *more = g_strdup_printf("Location: /index.html?test=%s\r\nCache-Control: no-store\r\n", phase);
        begin(out, "302 Found", "text/plain", 0, more);
        g_free(more);
    } else reply(out, "400 Unknown fixture phase", "text/plain", "Unknown fixture phase", 21);
    g_free(phase);
    g_free(file);
}

static void folder_file(GOutputStream *out, char *path)
{
    static const struct { const char *name, *type; } types[] = {
        /* Some websites have AVIF pictures behind such names */
        {"mobile.jpg", "image/avif"}, {"mobile.png", "image/avif"},
        {".html", "text/html"}, {".png", "image/png"}, {".jpg", "image/jpeg"}, {".webp", "image/webp"}, {".gif", "image/gif"},
        {".avif", "image/avif"}, {".webm", "video/webm"}, {".mp4", "video/mp4"}, {"", "application/octet-stream"}};
    if (!strcmp(path, "/launch")) {
        launch(out);
        return;
    }
    path[strcspn(path, "?#")] = '\0';
    const char *name = path[1] ? path + 1 : "index.html";
    char *file = g_build_filename(folder, name, NULL), *data = NULL;
    gsize size, type = 0;
    while (!g_str_has_suffix(name, types[type].name)) type++;
    if (name[0] == '.' || strchr(name, '/') || !g_file_get_contents(file, &data, &size, NULL))
        reply(out, "404 Not Found", "text/plain", "Not found", 9);
    else reply(out, "200 OK", types[type].type, data, size);
    g_free(data);
    g_free(file);
}

static gboolean serve(GThreadedSocketService *service, GSocketConnection *connection, GObject *source, gpointer data)
{
    (void)service; (void)source; (void)data;
    GDataInputStream *in = g_data_input_stream_new(g_io_stream_get_input_stream(G_IO_STREAM(connection)));
    GOutputStream *out = g_io_stream_get_output_stream(G_IO_STREAM(connection));
    g_data_input_stream_set_newline_type(in, G_DATA_STREAM_NEWLINE_TYPE_ANY);
    char *first = g_data_input_stream_read_line(in, NULL, NULL, NULL), *line, *cookie_header = g_strdup("");
    while ((line = g_data_input_stream_read_line(in, NULL, NULL, NULL)) && *line) {
        if (!g_ascii_strncasecmp(line, "Cookie:", 7)) {
            g_free(cookie_header);
            cookie_header = g_strdup(line + 7);
        }
        g_free(line);
    }
    g_free(line);
    char **words = g_strsplit(first ? first : "", " ", 3);
    if (g_strv_length(words) < 2 || strcmp(words[0], "GET") || words[1][0] != '/')
        reply(out, "501 Not Implemented", "text/plain", "Only GET", 8);
    else if (folder) folder_file(out, words[1]);
    else downloads(out, words[1], cookie_header);
    g_strfreev(words);
    g_free(cookie_header);
    g_free(first);
    g_object_unref(in);
    return TRUE;
}

int main(int argc, char **argv)
{
    guint64 port = 0;
    gboolean just_downloads = argc > 1 && !strcmp(argv[1], "downloads");
    if (argc < 2 || argc > 3 || (argc == 3 && !g_ascii_string_to_unsigned(argv[2], 10, 1, 65535, &port, NULL))) {
        g_printerr("usage: fixture-server downloads|FOLDER [PORT]\n");
        return 2;
    }
    if (!just_downloads) folder = argv[1];
    if (!port) port = just_downloads ? 8897 : 8899;
    observations = g_string_new(NULL);
    GSocketService *service = g_threaded_socket_service_new(16);
    GInetAddress *here = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
    GSocketAddress *address = g_inet_socket_address_new(here, (guint16)port);
    GError *error = NULL;
    if (!g_socket_listener_add_address(G_SOCKET_LISTENER(service), address, G_SOCKET_TYPE_STREAM, G_SOCKET_PROTOCOL_TCP, NULL, NULL, &error)) {
        g_printerr("fixture-server: %s\n", error->message);
        return 1;
    }
    g_signal_connect(service, "run", G_CALLBACK(serve), NULL);
    g_print("http://127.0.0.1:%u/\n", (guint)port);
    g_main_loop_run(g_main_loop_new(NULL, FALSE));
}
