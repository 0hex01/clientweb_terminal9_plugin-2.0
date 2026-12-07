#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <gtk/gtkx.h>

#include <signal.h>
#include <string>
#include <unistd.h>

namespace {
pid_t helper_pid = -1;
bool helper_started = false;
guint helper_start_source = 0;

gboolean on_delete(GtkWidget*, GdkEvent*, gpointer)
{
    if (helper_pid > 0)
        kill(helper_pid, SIGTERM);
    gtk_main_quit();
    return FALSE;
}

gboolean start_helper(gpointer data)
{
    auto* view = GTK_WIDGET(data);
    if (helper_started || !gtk_widget_get_realized(view))
        return G_SOURCE_CONTINUE;
    GtkAllocation allocation;
    gtk_widget_get_allocation(view, &allocation);
    if (allocation.width <= 1 || allocation.height <= 1)
        return G_SOURCE_CONTINUE;
    const auto xid = gtk_socket_get_id(GTK_SOCKET(view));
    g_printerr("GtkSocket XID=%lu allocation=%dx%d\n",
               static_cast<unsigned long>(xid), allocation.width,
               allocation.height);
    const std::string parent = "--parent-xid=" + std::to_string(xid);
    const std::string width = "--width=" + std::to_string(allocation.width);
    const std::string height = "--height=" + std::to_string(allocation.height);
    gchar* argv[] = {
        const_cast<gchar*>("./cef-browser-helper.bin"),
        const_cast<gchar*>(parent.c_str()),
        const_cast<gchar*>(width.c_str()),
        const_cast<gchar*>(height.c_str()),
        const_cast<gchar*>("--url=data:text/html;base64,PGh0bWw+PHN0eWxlPmh0bWwsYm9keXttYXJnaW46MDtiYWNrZ3JvdW5kOiNmZjAwZmZ9PC9zdHlsZT48Ym9keT5DRUY8L2JvZHk+PC9odG1sPg=="),
        nullptr
    };
    GError* error = nullptr;
    if (!g_spawn_async(nullptr, argv, nullptr, G_SPAWN_DO_NOT_REAP_CHILD,
                       nullptr, nullptr, &helper_pid, &error)) {
        g_warning("Unable to start CEF helper: %s", error->message);
        g_error_free(error);
    } else {
        helper_started = true;
    }
    helper_start_source = 0;
    return G_SOURCE_REMOVE;
}

void on_realize(GtkWidget* view, gpointer)
{
    if (!helper_started && helper_start_source == 0)
        helper_start_source = g_timeout_add(100, start_helper, view);
}

void on_size_allocate(GtkWidget* view, GtkAllocation*, gpointer)
{
    on_realize(view, nullptr);
}
} // namespace

int main(int argc, char** argv)
{
    g_setenv("GDK_BACKEND", "x11", FALSE);
    gtk_init(&argc, &argv);

    GtkWidget* window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(window), "ClientWeb Chromium Embed Probe");
    gtk_window_set_default_size(GTK_WINDOW(window), 1120, 760);
    g_signal_connect(window, "delete-event", G_CALLBACK(on_delete), nullptr);

    GtkWidget* view = gtk_socket_new();
    gtk_widget_set_hexpand(view, TRUE);
    gtk_widget_set_vexpand(view, TRUE);
    gtk_widget_set_size_request(view, 1120, 760);
    gtk_widget_set_can_focus(view, TRUE);
    gtk_container_add(GTK_CONTAINER(window), view);
    g_signal_connect(view, "realize", G_CALLBACK(on_realize), nullptr);
    g_signal_connect(view, "size-allocate", G_CALLBACK(on_size_allocate),
                     nullptr);

    gtk_widget_show_all(window);
    gtk_main();
    return 0;
}
