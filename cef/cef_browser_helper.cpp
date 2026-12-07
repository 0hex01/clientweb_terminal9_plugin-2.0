#include "include/cef_app.h"
#include "include/cef_browser.h"
#include "include/cef_client.h"
#include "include/cef_command_line.h"
#include "include/cef_context_menu_handler.h"
#include "include/cef_display_handler.h"
#include "include/cef_life_span_handler.h"
#include "include/cef_load_handler.h"
#include "include/cef_render_handler.h"

#include <gtk/gtk.h>
#include <gdk/gdkx.h>
#include <gtk/gtkx.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <limits.h>
#include <mutex>
#include <string>
#include <unistd.h>
#include <vector>

#ifndef CLIENTWEB_CEF_ROOT
#define CLIENTWEB_CEF_ROOT ""
#endif

namespace {

constexpr int kOpenLinkInClientWebWindow = MENU_ID_USER_FIRST + 1;
constexpr int kOpenImageInClientWebWindow = MENU_ID_USER_FIRST + 2;

class BrowserClient final : public CefClient,
                            public CefLifeSpanHandler,
                            public CefLoadHandler,
                            public CefDisplayHandler,
                            public CefRenderHandler,
                            public CefContextMenuHandler {
public:
    explicit BrowserClient(GtkWidget* view) : view_(view) {}

    CefRefPtr<CefLifeSpanHandler> GetLifeSpanHandler() override
    {
        return this;
    }

    CefRefPtr<CefLoadHandler> GetLoadHandler() override
    {
        return this;
    }

    CefRefPtr<CefDisplayHandler> GetDisplayHandler() override
    {
        return this;
    }

    CefRefPtr<CefRenderHandler> GetRenderHandler() override
    {
        return this;
    }

    CefRefPtr<CefContextMenuHandler> GetContextMenuHandler() override
    {
        return this;
    }

    void OnAfterCreated(CefRefPtr<CefBrowser> browser) override
    {
        {
            std::lock_guard<std::mutex> lock(browser_mutex_);
            browser_ = browser;
        }
        browser->GetHost()->WasResized();
        browser->GetHost()->Invalidate(PET_VIEW);
        std::cout << "READY\t" << browser->GetIdentifier() << std::endl;
    }

    void OnBeforeClose(CefRefPtr<CefBrowser>) override
    {
        gtk_main_quit();
    }

    void GetViewRect(CefRefPtr<CefBrowser>, CefRect& rect) override
    {
        rect = CefRect(0, 0, std::max(1, width_.load()),
                       std::max(1, height_.load()));
    }

    void OnPaint(CefRefPtr<CefBrowser>, PaintElementType type,
                 const RectList&, const void* buffer, int width,
                 int height) override
    {
        if (type != PET_VIEW || width <= 0 || height <= 0)
            return;
        {
            std::lock_guard<std::mutex> lock(frame_mutex_);
            frame_.assign(static_cast<const unsigned char*>(buffer),
                          static_cast<const unsigned char*>(buffer) +
                              static_cast<size_t>(width) * height * 4);
            frame_width_ = width;
            frame_height_ = height;
        }
        g_main_context_invoke(
            nullptr,
            [](gpointer data) -> gboolean {
                gtk_widget_queue_draw(GTK_WIDGET(data));
                return G_SOURCE_REMOVE;
            },
            view_);
    }

    void SetSize(int width, int height)
    {
        width_.store(std::max(1, width));
        height_.store(std::max(1, height));
        CefRefPtr<CefBrowser> browser;
        {
            std::lock_guard<std::mutex> lock(browser_mutex_);
            browser = browser_;
        }
        if (browser)
            browser->GetHost()->WasResized();
    }

    gboolean Draw(cairo_t* cr)
    {
        std::lock_guard<std::mutex> lock(frame_mutex_);
        if (frame_.empty() || frame_width_ <= 0 || frame_height_ <= 0)
            return FALSE;
        cairo_surface_t* surface = cairo_image_surface_create_for_data(
            frame_.data(), CAIRO_FORMAT_ARGB32, frame_width_, frame_height_,
            frame_width_ * 4);
        GtkAllocation allocation;
        gtk_widget_get_allocation(view_, &allocation);
        cairo_save(cr);
        cairo_scale(cr,
                    static_cast<double>(allocation.width) / frame_width_,
                    static_cast<double>(allocation.height) / frame_height_);
        cairo_set_source_surface(cr, surface, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        cairo_surface_destroy(surface);
        return TRUE;
    }

    void OnLoadEnd(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
                   int http_status_code) override
    {
        std::cout << "LOAD\t" << frame->GetURL() << '\t'
                  << http_status_code << std::endl;
    }

    void OnLoadError(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
                     ErrorCode error_code, const CefString& error_text,
                     const CefString& failed_url) override
    {
        std::cout << "LOAD_ERROR\t" << static_cast<int>(error_code) << '\t'
                  << failed_url.ToString() << '\t'
                  << error_text.ToString() << std::endl;
    }

    void OnAddressChange(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame> frame,
                         const CefString& url) override
    {
        if (frame->IsMain())
            std::cout << "URL\t" << url.ToString() << std::endl;
    }

    void OnTitleChange(CefRefPtr<CefBrowser>, const CefString& title) override
    {
        std::cout << "TITLE\t" << title.ToString() << std::endl;
    }

    void OnBeforeContextMenu(CefRefPtr<CefBrowser>, CefRefPtr<CefFrame>,
                             CefRefPtr<CefContextMenuParams> params,
                             CefRefPtr<CefMenuModel> model) override
    {
        if (params->GetLinkUrl().empty() && params->GetSourceUrl().empty())
            return;
        model->AddSeparator();
        if (!params->GetLinkUrl().empty())
            model->AddItem(kOpenLinkInClientWebWindow,
                           "Open Link in New ClientWeb Window");
        if (!params->GetSourceUrl().empty())
            model->AddItem(kOpenImageInClientWebWindow,
                           "Open Image in New ClientWeb Window");
    }

    bool OnContextMenuCommand(CefRefPtr<CefBrowser>,
                              CefRefPtr<CefFrame>,
                              CefRefPtr<CefContextMenuParams> params,
                              int command_id,
                              EventFlags) override
    {
        if (command_id == kOpenLinkInClientWebWindow) {
            std::cout << "OPEN_LINK_WINDOW\t"
                      << params->GetLinkUrl().ToString() << std::endl;
            return true;
        }
        if (command_id == kOpenImageInClientWebWindow) {
            std::cout << "OPEN_IMAGE_WINDOW\t"
                      << params->GetSourceUrl().ToString() << std::endl;
            return true;
        }
        return false;
    }

private:
    GtkWidget* view_;
    std::atomic<int> width_{1};
    std::atomic<int> height_{1};
    std::mutex frame_mutex_;
    std::mutex browser_mutex_;
    std::vector<unsigned char> frame_;
    int frame_width_ = 0;
    int frame_height_ = 0;
    CefRefPtr<CefBrowser> browser_;
    IMPLEMENT_REFCOUNTING(BrowserClient);
};

class BrowserApp final : public CefApp, public CefBrowserProcessHandler {
public:
    void OnBeforeCommandLineProcessing(
        const CefString& process_type,
        CefRefPtr<CefCommandLine> command_line) override
    {
        const std::string resources =
            std::string(CLIENTWEB_CEF_ROOT) + "/Release";
        const std::string locales = resources + "/locales";
        command_line->AppendSwitchWithValue("resources-dir-path", resources);
        command_line->AppendSwitchWithValue("locales-dir-path", locales);
        if (!std::getenv("CLIENTWEB_ENABLE_GPU"))
            command_line->AppendSwitch("disable-gpu");
    }

    CefRefPtr<CefBrowserProcessHandler> GetBrowserProcessHandler() override
    {
        return this;
    }

    void OnContextInitialized() override
    {
        std::cerr << "CEF browser context initialized" << std::endl;
    }

private:
    IMPLEMENT_REFCOUNTING(BrowserApp);
};

std::string browser_url;
bool browser_created = false;
CefRefPtr<BrowserClient> browser_client;

gboolean on_view_draw(GtkWidget*, cairo_t* cr, gpointer data)
{
    return static_cast<BrowserClient*>(data)->Draw(cr);
}

void on_view_size_allocate(GtkWidget*, GtkAllocation* allocation,
                           gpointer data)
{
    static_cast<BrowserClient*>(data)->SetSize(allocation->width,
                                               allocation->height);
}

void create_browser_when_sized(GtkWidget* view, GtkAllocation* allocation,
                               gpointer)
{
    if (browser_created || allocation->width <= 1 || allocation->height <= 1)
        return;
    GtkWidget* plug = gtk_widget_get_toplevel(view);
    GdkWindow* plug_window = gtk_widget_get_window(plug);
    if (!plug_window)
        return;

    CefWindowInfo window_info;
    window_info.SetAsWindowless(gdk_x11_window_get_xid(plug_window));
    CefBrowserSettings browser_settings;
    browser_settings.background_color = CefColorSetARGB(255, 255, 255, 255);
    browser_client = new BrowserClient(view);
    g_signal_connect(view, "draw", G_CALLBACK(on_view_draw),
                     browser_client.get());
    g_signal_connect(view, "size-allocate",
                     G_CALLBACK(on_view_size_allocate),
                     browser_client.get());
    browser_client->SetSize(allocation->width, allocation->height);
    if (CefBrowserHost::CreateBrowser(window_info, browser_client, browser_url,
                                      browser_settings, nullptr, nullptr))
        browser_created = true;
}

} // namespace

int main(int argc, char* argv[])
{
    auto switch_value = [argc, argv](const std::string& name) {
        const std::string prefix = "--" + name + "=";
        for (int i = 1; i < argc; ++i) {
            const std::string arg = argv[i];
            if (arg.rfind(prefix, 0) == 0)
                return arg.substr(prefix.size());
        }
        return std::string();
    };
    const auto socket_id = static_cast<CefWindowHandle>(
        std::strtoull(switch_value("parent-xid").c_str(), nullptr, 10));
    const int width = std::max(1, std::atoi(switch_value("width").c_str()));
    const int height = std::max(1, std::atoi(switch_value("height").c_str()));
    const std::string url = switch_value("url");

    CefMainArgs main_args(argc, argv);
    CefRefPtr<BrowserApp> app(new BrowserApp);
    const int sub_process_result = CefExecuteProcess(main_args, app, nullptr);
    if (sub_process_result >= 0)
        return sub_process_result;

    CefSettings settings;
    settings.external_message_pump = false;
    settings.multi_threaded_message_loop = true;
    settings.windowless_rendering_enabled = true;
    char executable_path[PATH_MAX] = {};
    if (!realpath(argv[0], executable_path)) {
        std::cerr << "Unable to resolve CEF helper executable path"
                  << std::endl;
        return 1;
    }
    CefString(&settings.browser_subprocess_path) = executable_path;
    CefString(&settings.resources_dir_path) =
        std::string(CLIENTWEB_CEF_ROOT) + "/Release";
    CefString(&settings.locales_dir_path) =
        std::string(CLIENTWEB_CEF_ROOT) + "/Release/locales";
    CefString(&settings.root_cache_path) =
        "/home/user/.local/share/clientweb/chromium";
    CefString(&settings.cache_path) =
        "/home/user/.local/share/clientweb/chromium/Default";
    std::cerr << "CEF resources: " << CLIENTWEB_CEF_ROOT
              << "/Release" << std::endl;
    if (!CefInitialize(main_args, settings, app, nullptr)) {
        std::cerr << "CEF initialization failed" << std::endl;
        return CefGetExitCode();
    }
    std::cerr << "CEF initialization succeeded" << std::endl;

    gtk_init(&argc, &argv);
    if (!socket_id) {
        std::cerr << "Missing GtkSocket XID" << std::endl;
        CefShutdown();
        return 1;
    }

    GtkWidget* plug = gtk_plug_new(static_cast<Window>(socket_id));
    GtkWidget* container = gtk_drawing_area_new();
    gtk_widget_set_has_window(container, TRUE);
    gtk_widget_set_size_request(container, width, height);
    gtk_container_add(GTK_CONTAINER(plug), container);
    browser_url = url.empty() ? "about:blank" : url;
    g_signal_connect(container, "size-allocate",
                     G_CALLBACK(create_browser_when_sized), nullptr);
    gtk_widget_show_all(plug);

    gtk_main();
    gtk_widget_destroy(plug);
    CefShutdown();
    return 0;
}
