#include "ImageIO.h"
#include "TextureDb.h"
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

// CMake already defines these on the command line (target_compile_definitions).
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <d3d11.h>
#include <commdlg.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cwctype>
#include <cstdio>
#include <filesystem>
#include <cstdint>
#include <iterator>
#include <fstream>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

using Microsoft::WRL::ComPtr;

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace {
constexpr wchar_t WindowClass[] = L"TexDBEditor.ImGui";
constexpr size_t InvalidIndex = static_cast<size_t>(-1);

enum class Language { English, Russian };
enum class TextId { AppTitle, File, Open, Save, SaveAs, Exit, Texture, Replace, Add, Export, Delete, View, Fit, ActualSize, Language, English, Russian, Search, Name, Size, Alpha, State, Preview, Properties, NoDatabase, OpenHint, NoSelection,Dimensions, AlphaMode, MipMode, Affiliate, Yes, No, Platforms, PreviewSource, TxtRow, NewState, ModifiedState, AffiliateState, OriginalState, Zoom, About, AboutText, UnsavedTitle, UnsavedText, ExistingTitle, ExistingText, DeleteTitle, DeleteText, SaveComplete, OpenDialog, ReplaceDialog, AddDialog, ExportDialog, FolderDialog, StatusReplaced, StatusAdded, StatusDeleted, StatusSaved, StatusSavedInPlace, StatusExported, ErrorTitle, DecodeUnavailable, SelectAll, SelectedCount, BatchReplaced, BatchExported, BatchDeleted, BatchMissing, BatchFailed, DeleteManyText, ReplaceFolderDialog, ExportFolderDialog, DropAdded, DropIgnored, DropSameName, DropNew, DropConfirmTitle, DropContinue, DropNoImages, BatchWillReplace, BatchWillAdd, BatchApply, BatchCancel, BatchSizeDiffers, BatchRowHint, AffiliateNoReplace, AffiliateSkipped, BatchBlocked, BatchBlockedHint, UsesImageOf, UsedByAffiliates, GoTo, AndMore, BatchViaAffiliate, BatchViaTip, BatchDuplicateHint, AffiliateRedirected, AffiliateRedirectText, AffiliateRedirectQuestion };

const char* tr(Language lang, TextId id) {
    const bool ru = lang == Language::Russian;
    switch (id) {
    case TextId::AppTitle:
        return ru ? "TexDB Editor" : "TexDB Editor";
    case TextId::File:
        return ru ? "Файл" : "File";
    case TextId::Open:
        return ru ? "Открыть базу..." : "Open database...";
    case TextId::Save:
        return ru ? "Сохранить" : "Save";
    case TextId::SaveAs:
        return ru ? "Сохранить как..." : "Save As...";
    case TextId::Exit:
        return ru ? "Выход" : "Exit";
    case TextId::Texture:
        return ru ? "Текстура" : "Texture";
    case TextId::Replace:
        return ru ? "Заменить" : "Replace";
    case TextId::Add:
        return ru ? "Добавить PNG" : "Add PNG";
    case TextId::Export:
        return ru ? "Экспорт PNG" : "Export PNG";
    case TextId::Delete:
        return ru ? "Удалить" : "Delete";
    case TextId::View:
        return ru ? "Вид" : "View";
    case TextId::Fit:
        return ru ? "Вписать" : "Fit";
    case TextId::ActualSize:
        return ru ? "100%" : "100%";
    case TextId::Language:
        return ru ? "Язык" : "Language";
    case TextId::English:
        return "English";
    case TextId::Russian:
        return "Русский";
    case TextId::Search:
        return ru ? "Поиск текстур..." : "Search textures...";
    case TextId::Name:
        return ru ? "Имя" : "Name";
    case TextId::Size:
        return ru ? "Размер" : "Size";
    case TextId::Alpha:
        return "Alpha";
    case TextId::State:
        return ru ? "Состояние" : "State";
    case TextId::Preview:
        return ru ? "Предпросмотр" : "Preview";
    case TextId::Properties:
        return ru ? "Свойства" : "Properties";
    case TextId::NoDatabase:
        return ru ? "База текстур не открыта" : "No texture database is open";
    case TextId::OpenHint:
        return ru ? "Откройте texdb txt или перетащите его в окно." : "Open a texdb txt file or drop it here.";
    case TextId::NoSelection:
        return ru ? "Выберите текстуру слева" : "Select a texture on the left";
    case TextId::Dimensions:
        return ru ? "Размер" : "Dimensions";
    case TextId::AlphaMode:
        return ru ? "Режим alpha" : "Alpha mode";
    case TextId::MipMode:
        return ru  ? "Mip mode (TXT)" : "Mip mode (TXT)";
    case TextId::Affiliate:
        return "Affiliate";
    case TextId::Yes:
        return ru ? "да" : "yes";
    case TextId::No:
        return ru ? "нет" : "no";
    case TextId::Platforms:
        return ru ? "Платформы" : "Platforms";
    case TextId::PreviewSource:
        return ru ? "Источник превью" : "Preview source";
    case TextId::TxtRow:
        return ru ? "Строка txt" : "txt row";
    case TextId::NewState:
        return ru  ? "новая" : "new";
    case TextId::ModifiedState:
        return ru ? "изменена" : "modified";
    case TextId::AffiliateState:
        return "affiliate";
    case TextId::OriginalState:
        return ru ? "оригинал" : "original";
    case TextId::Zoom:
        return ru ? "масштаб" : "zoom";
    case TextId::About:
        return ru ? "О программе" : "About";
    case TextId::AboutText:
        if (ru) {
            return "Редактор GTA SA .txt/.dat/.toc texture database.\n"
                   "Изменённые текстуры сохраняются как RGBA8888, mipmode=0.\n"
                   "Исходные файлы Save As не перезаписывает.";
        }

        return "Editor for GTA SA .txt/.dat/.toc texture databases.\n"
               "Modified textures are saved as RGBA8888, mipmode=0.\n"
               "Save As never overwrites source files.";
    case TextId::UnsavedTitle:
        return ru ? "Несохранённые изменения" : "Unsaved changes";
    case TextId::UnsavedText:
        return ru ? "В текущей базе есть несохранённые изменения. Отбросить их?" : "There are unsaved edits in the current database. Discard them?";
    case TextId::ExistingTitle:
        return ru ? "Текстура уже существует" : "Existing texture";
    case TextId::ExistingText:
        return ru ? "Текстура уже существует. Заменить её?" : "The texture already exists. Replace it?";
    case TextId::DeleteTitle:
        return ru  ? "Удаление текстуры" : "Delete texture";
    case TextId::DeleteText:
        return ru ? "Удалить выбранную текстуру из пересобранной базы?" : "Delete the selected texture from the rebuilt database?";
    case TextId::SaveComplete:
        return ru ? "сохранение завершено" : "save complete";
    case TextId::OpenDialog:
        return ru ? "Открыть TXT базы текстур" : "Open texture database TXT";
    case TextId::ReplaceDialog:
        return ru ? "Заменить выбранную текстуру" : "Replace selected texture";
    case TextId::AddDialog:
        return ru ? "Добавить новую текстуру" : "Add new texture";
    case TextId::ExportDialog:
        return ru ? "Экспорт текстуры в PNG" : "Export texture to PNG";
    case TextId::FolderDialog:
        return ru ? "Выберите папку для пересобранной базы" : "Choose output folder for rebuilt database";
    case TextId::StatusReplaced:
        return ru ? "Текстура заменена в памяти. Используйте «Сохранить как», чтобы пересобрать базу." : "Texture replaced in memory. Use Save As to rebuild the database.";
    case TextId::StatusAdded:
        return ru ? "Текстура добавлена/обновлена в памяти." : "Texture added/updated in memory.";
    case TextId::StatusDeleted:
        return ru ? "Текстура помечена на удаление. Исходные файлы не изменены." : "Texture marked for deletion. Source files are untouched.";
    case TextId::StatusSaved:
        return ru ? "База успешно пересобрана" : "Database rebuilt successfully";
    case TextId::StatusSavedInPlace:
        return ru ? "База сохранена, резервные копии: *.bak" : "Database saved, backups kept as *.bak";
    case TextId::StatusExported:
        return ru ? "PNG экспортирован" : "PNG exported";
    case TextId::ErrorTitle:
        return ru ? "Ошибка" : "Error";
    case TextId::DecodeUnavailable:
        return ru ? "превью недоступно" : "preview unavailable";
    case TextId::SelectAll:
        return ru ? "Выбрать все" : "Select all";
    case TextId::SelectedCount:
        return ru ? "выбрано" : "selected";
    case TextId::BatchReplaced:
        return ru ? "Заменено" : "Replaced";
    case TextId::BatchExported:
        return ru ? "Экспортировано" : "Exported";
    case TextId::BatchDeleted:
        return ru ? "Помечено на удаление" : "Marked for deletion";
    case TextId::BatchMissing:
        return ru ? "без подходящего файла" : "without a matching file";
    case TextId::BatchFailed:
        return ru ? "с ошибкой" : "failed";
    case TextId::DeleteManyText:
        return ru ? "текстур будут удалены из пересобранной базы. Продолжить?" : "textures will be removed from the rebuilt database. Continue?";
    case TextId::ReplaceFolderDialog:
        return ru ? "Папка с PNG-файлами, названными как текстуры" : "Folder with PNG files named like the textures";
    case TextId::ExportFolderDialog:
        return ru ? "Папка для экспорта PNG-файлов" : "Folder to export PNG files into";
    case TextId::DropAdded:
        return ru ? "Добавлено" : "Added";
    case TextId::DropIgnored:
        return ru ? "пропущено (не изображения)" : "skipped (not images)";
    case TextId::DropSameName:
        return ru ? "с таким же именем (будут заменены)" : "with the same name (will be replaced)";
    case TextId::DropNew:
        return ru ? "новых (будут добавлены)" : "new (will be added)";
    case TextId::DropConfirmTitle:
        return ru ? "Добавление файлов" : "Add files";
    case TextId::DropContinue:
        return ru ? "Продолжить?" : "Continue?";
    case TextId::DropNoImages:
        return ru ? "Нет изображений PNG, JPG или BMP для добавления" : "No PNG, JPG or BMP images to add";
    case TextId::BatchWillReplace:
        return ru ? "Заменить" : "Replace";
    case TextId::BatchWillAdd:
        return ru ? "Новых" : "New";
    case TextId::BatchRowHint:
        return ru ? "Снимите галочку, чтобы пропустить файл" : "Untick a file to skip it";
    case TextId::AffiliateNoReplace:
        return ru ? "Affiliate-текстуры нельзя заменять." : "Affiliate textures cannot be replaced.";
    case TextId::AffiliateSkipped:
        return ru ? "affiliate пропущено" : "affiliate skipped";
    case TextId::BatchBlocked:
        return ru ? "Заблокировано" : "Blocked";
    case TextId::BatchBlockedHint:
        return ru ? "Текстура, которую использует этот affiliate, не найдена:" : "The texture this affiliate uses was not found:";
    case TextId::BatchViaAffiliate:
        return ru ? "Через affiliate" : "Via affiliate";
    case TextId::BatchViaTip:
        return ru ? "Это имя affiliate. Вместо него заменяется текстура, которую он использует (изменятся и все affiliate, использующие её):" : "This name is an affiliate. The texture it uses is replaced instead (every affiliate that uses it changes too):";
    case TextId::BatchDuplicateHint:
        return ru ? "Другой файл уже заменяет эту текстуру:" : "Another file already replaces this texture:";
    case TextId::AffiliateRedirected:
        return ru ? "через affiliate" : "via affiliate";
    case TextId::AffiliateRedirectText:
        return ru ? "- это affiliate, он использует изображение" : "is an affiliate, it uses the image of";
    case TextId::AffiliateRedirectQuestion:
        return ru ? "Заменить эту текстуру новым изображением? Изменятся и все affiliate, которые её используют." : "Replace that texture with this image instead? Every affiliate that uses it changes too.";
    case TextId::UsesImageOf:
        return ru ? "Использует изображение" : "Uses image of";
    case TextId::UsedByAffiliates:
        return ru ? "Используется в" : "Used by";
    case TextId::GoTo:
        return ru ? "Перейти" : "Go to";
    case TextId::AndMore:
        return ru ? "ещё" : "more";
    case TextId::BatchApply:
        return ru ? "Применить" : "Apply";
    case TextId::BatchCancel:
        return ru ? "Отмена" : "Cancel";
    case TextId::BatchSizeDiffers:
        return ru ? "Размер отличается от текущей текстуры" : "Size differs from the current texture";
    }
    return "";
}

// One file of a bulk add/replace that waits for the user's confirmation.
struct BatchItem {
    std::string name;             // texture name (file name without extension)
    std::filesystem::path path;
    bool replaces{false};         // true: a texture with this name exists, false: new texture
    std::uint32_t newWidth{0};    // 0 when the image header could not be read
    std::uint32_t newHeight{0};
    std::uint32_t currentWidth{0};  // size of the texture that gets replaced (0 for new textures)
    std::uint32_t currentHeight{0};
    bool include{true};           // unticked entries are skipped
    bool viaAffiliate{false};     // the name is an affiliate: the texture it uses gets replaced instead
    std::string targetName;       // texture that is really replaced (the name itself, or the affiliate's texture)
    bool blocked{false};          // never applied: target missing, or another file already replaces the same texture
    bool blockedDuplicate{false}; // blocked because another file replaces the same texture
};

struct AppState {
    HWND hwnd{};
    Language language{Language::English};
    std::unique_ptr<texdb::TextureDatabase> db;
    std::vector<size_t> visible;        // entry indices in the order the list shows them
    texdb::ListSortKey sortKey{texdb::ListSortKey::None}; // list order only, never changes the database
    bool sortAscending{true};
    std::vector<size_t> selectedAffiliates; // affiliates that use the selected texture
    bool scrollToSelected{};
    size_t pendingGoTo{static_cast<size_t>(-1)}; // texture to jump to at the start of the next frame
    bool applyBatchRequested{};                  // bulk add confirmed: apply at the start of the next frame
    std::vector<BatchItem> batchItems; // bulk add/replace waiting for confirmation
    size_t batchIgnored{};
    bool batchActive{};
    bool batchOpenRequested{};
    size_t selected{InvalidIndex};      // entry shown in the preview
    std::set<size_t> marked;            // entries selected for batch actions
    size_t anchor{InvalidIndex};        // last clicked row, origin for Shift+click
    std::optional<texdb::ImageRGBA> preview;
    std::string previewSource;
    ComPtr<ID3D11ShaderResourceView> previewSrv;
    char search[256]{};
    bool dirty{};
    bool fitPreview{true};
    float zoom{1.0f};
    std::string status{"Open a texdb txt file to begin"};
};
AppState g;

ComPtr<ID3D11Device> g_device;
ComPtr<ID3D11DeviceContext> g_context;
ComPtr<IDXGISwapChain> g_swapChain;
ComPtr<ID3D11RenderTargetView> g_rtv;

std::wstring widen(const std::string& text) {
    if (text.empty()) {
        return {};
    }

    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<size_t>(std::max(length, 0)), L'\0');

    if (length > 0) {
        MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    }
    return result;
}

std::string narrowUtf8(const std::wstring& text) {
    if (text.empty()) {
        return {};
    }

    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<size_t>(std::max(length, 0)), '\0');

    if (length > 0) {
        WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr, nullptr);
    }
    return result;
}

std::string lowerAsciiUtf8(std::string text) {
    for (char& ch : text) {
        if (ch >= 'A' && ch <= 'Z') {
            ch = static_cast<char>(ch + ('a' - 'A'));
        }
    }
    return text;
}

void errorBox(const std::string& text) {
    const std::wstring title = widen(tr(g.language, TextId::ErrorTitle));
    MessageBoxW(g.hwnd, widen(text).c_str(), title.c_str(), MB_OK | MB_ICONERROR);
}

std::optional<std::filesystem::path> pickOpen(const wchar_t* title, const wchar_t* filter) {
    wchar_t pathBuffer[32768]{};
    OPENFILENAMEW dialog{sizeof(dialog)};

    dialog.hwndOwner = g.hwnd;
    dialog.lpstrTitle = title;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = pathBuffer;
    dialog.nMaxFile = static_cast<DWORD>(std::size(pathBuffer));
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER;

    if (!GetOpenFileNameW(&dialog)) {
        return std::nullopt;
    }
    return std::filesystem::path(pathBuffer);
}

// Several files at once (Add dialog). One selected file comes back as a full path; several
// come back as "folder\0file1\0file2\0\0".
std::vector<std::filesystem::path> pickOpenMany(const wchar_t* title, const wchar_t* filter) {
    std::vector<wchar_t> pathBuffer(262144, L'\0');
    OPENFILENAMEW dialog{sizeof(dialog)};

    dialog.hwndOwner = g.hwnd;
    dialog.lpstrTitle = title;
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = pathBuffer.data();
    dialog.nMaxFile = static_cast<DWORD>(pathBuffer.size());
    dialog.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_EXPLORER | OFN_ALLOWMULTISELECT;

    std::vector<std::filesystem::path> result;
    if (!GetOpenFileNameW(&dialog)) {
        return result;
    }

    const std::wstring first(pathBuffer.data());
    const wchar_t* next = pathBuffer.data() + first.size() + 1;
    if (*next == L'\0') {
        result.emplace_back(first);
        return result;
    }
    const std::filesystem::path folder(first);
    while (*next != L'\0') {
        const std::wstring name(next);
        result.push_back(folder / name);
        next += name.size() + 1;
    }
    return result;
}

// hash32 of the image file's bytes: the png= value of a TXT row.
std::optional<std::uint32_t> fileHash(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) {
        return std::nullopt;
    }
    const std::vector<char> bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    return texdb::TextureDatabase::hash32(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size());
}

std::optional<std::filesystem::path> pickSavePng(const std::wstring& suggestedName) {
    wchar_t pathBuffer[32768]{};
    wcsncpy_s(pathBuffer, suggestedName.c_str(), _TRUNCATE);

    const wchar_t filter[] = L"PNG image (*.png)\0*.png\0All files (*.*)\0*.*\0\0";
    const std::wstring title = widen(tr(g.language, TextId::ExportDialog));

    OPENFILENAMEW dialog{sizeof(dialog)};
    dialog.hwndOwner = g.hwnd;
    dialog.lpstrTitle = title.c_str();
    dialog.lpstrFilter = filter;
    dialog.lpstrFile = pathBuffer;
    dialog.nMaxFile = static_cast<DWORD>(std::size(pathBuffer));
    dialog.lpstrDefExt = L"png";
    dialog.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST | OFN_EXPLORER;

    if (!GetSaveFileNameW(&dialog)) {
        return std::nullopt;
    }
    return std::filesystem::path(pathBuffer);
}

std::optional<std::filesystem::path> pickFolder(TextId titleId = TextId::FolderDialog) {
    IFileDialog* dialog = nullptr;
    const HRESULT createResult = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog));

    if (FAILED(createResult)) {
        return std::nullopt;
    }

    DWORD options = 0;
    dialog->GetOptions(&options);
    dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);

    const std::wstring title = widen(tr(g.language, titleId));
    dialog->SetTitle(title.c_str());

    if (FAILED(dialog->Show(g.hwnd))) {
        dialog->Release();
        return std::nullopt;
    }

    IShellItem* item = nullptr;
    if (FAILED(dialog->GetResult(&item)) || !item) {
        dialog->Release();
        return std::nullopt;
    }

    dialog->Release();

    PWSTR rawPath = nullptr;
    const HRESULT pathResult = item->GetDisplayName(SIGDN_FILESYSPATH, &rawPath);
    item->Release();

    if (FAILED(pathResult) || !rawPath) {
        return std::nullopt;
    }

    std::filesystem::path result(rawPath);
    CoTaskMemFree(rawPath);
    return result;
}

void releasePreview() {
    g.previewSrv.Reset();
    g.preview.reset();
    g.previewSource.clear();
}

void uploadPreviewTexture() {
    g.previewSrv.Reset();

    if (!g.preview || !g.preview->valid()) {
        return;
    }

    D3D11_TEXTURE2D_DESC textureDesc{};
    textureDesc.Width = g.preview->width;
    textureDesc.Height = g.preview->height;
    textureDesc.MipLevels = 0;
    textureDesc.ArraySize = 1;
    textureDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    textureDesc.SampleDesc.Count = 1;
    textureDesc.Usage = D3D11_USAGE_DEFAULT;
    textureDesc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    textureDesc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;

    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(g_device->CreateTexture2D(&textureDesc, nullptr, &texture))) {
        return;
    }

    g_context->UpdateSubresource(texture.Get(), 0, nullptr, g.preview->pixels.data(), g.preview->width * 4, 0);

    D3D11_SHADER_RESOURCE_VIEW_DESC viewDesc{};
    viewDesc.Format = textureDesc.Format;
    viewDesc.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    viewDesc.Texture2D.MostDetailedMip = 0;
    viewDesc.Texture2D.MipLevels = static_cast<UINT>(-1);

    if (SUCCEEDED(g_device->CreateShaderResourceView(texture.Get(), &viewDesc, &g.previewSrv))) {
        g_context->GenerateMips(g.previewSrv.Get());
    }
}

void rebuildVisible() {
    g.visible.clear();

    if (!g.db) {
        return;
    }

    const std::string searchText = lowerAsciiUtf8(g.search);

    for (size_t index = 0; index < g.db->entries().size(); ++index) {
        const auto& entry = g.db->entries()[index];

        if (entry.deleted) {
            continue;
        }

        if (!searchText.empty() &&
            lowerAsciiUtf8(entry.name).find(searchText) == std::string::npos) {
            continue;
        }

        g.visible.push_back(index);
    }

    // Display order only: the entries themselves (and so saved files) keep database order.
    g.db->sortIndices(g.visible, g.sortKey, g.sortAscending);

    // Drop marked entries that the current filter hides, so batch actions only touch what is on screen.
    const std::set<size_t> visibleSet(g.visible.begin(), g.visible.end());
    std::erase_if(g.marked, [&](size_t index) { return visibleSet.count(index) == 0; });
}

void selectTexture(size_t index) {
    if (!g.db || index >= g.db->entries().size()) {
        return;
    }

    g.selected = index;
    g.selectedAffiliates = g.db->affiliatesOf(index);
    releasePreview();

    try {
        g.preview = g.db->decode(index, &g.previewSource);
        uploadPreviewTexture();
    }
    catch (const std::exception& ex) {
        g.previewSource = std::string(tr(g.language, TextId::DecodeUnavailable)) + ": " + ex.what();
    }
}

bool confirmDiscard() {
    if (!g.dirty) {
        return true;
    }

    const std::wstring text = widen(tr(g.language, TextId::UnsavedText));
    const std::wstring title = widen(tr(g.language, TextId::UnsavedTitle));

    return MessageBoxW(g.hwnd, text.c_str(), title.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

void openDatabase(const std::filesystem::path& path) {
    if (!confirmDiscard()) {
        return;
    }

    try {
        auto database = std::make_unique<texdb::TextureDatabase>(texdb::TextureDatabase::Open(path));

        g.status = database->validationSummary();
        g.db = std::move(database);
        g.dirty = false;
        g.selected = InvalidIndex;
        g.marked.clear();
        g.anchor = InvalidIndex;
        g.search[0] = 0;

        releasePreview();
        rebuildVisible();

        if (!g.visible.empty()) {
            selectTexture(g.visible.front());
        }
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
    }
}

void commandOpen() {
    const wchar_t filter[] =  L"texture database (*.txt)\0*.txt\0All files (*.*)\0*.*\0\0";
    const std::wstring title = widen(tr(g.language, TextId::OpenDialog));

    if (auto path = pickOpen(title.c_str(), filter)) {
        openDatabase(*path);
    }
}

// Entries that a batch action applies to: the marked set when it holds more than one
// entry, otherwise just the entry in the preview.
std::vector<size_t> actionTargets() {
    if (g.marked.size() > 1) {
        return std::vector<size_t>(g.marked.begin(), g.marked.end());
    }
    if (g.db && g.selected != InvalidIndex && g.selected < g.db->entries().size()) {
        return {g.selected};
    }
    return {};
}

void selectOnly(size_t index) {
    g.marked.clear();
    g.marked.insert(index);
    g.anchor = index;
    selectTexture(index);
}

// Selects a texture from anywhere (e.g. the texture an affiliate uses) and scrolls the list to it.
void goToTexture(size_t index) {
    if (!g.db || index >= g.db->entries().size()) {
        return;
    }
    if (std::find(g.visible.begin(), g.visible.end(), index) == g.visible.end()) {
        g.search[0] = 0; // it is hidden by the search filter
        rebuildVisible();
    }
    selectOnly(index);
    g.scrollToSelected = true;
}

void selectAllVisible() {
    if (!g.db || g.visible.empty()) {
        return;
    }

    g.marked.clear();
    g.marked.insert(g.visible.begin(), g.visible.end());
    g.anchor = g.visible.front();

    if (g.selected == InvalidIndex || g.marked.count(g.selected) == 0) {
        selectTexture(g.visible.front());
    }
}

// Click on a table row: plain = only this row, Ctrl = toggle, Shift = range from the anchor.
void handleRowClick(size_t index, bool ctrl, bool shift) {
    if (shift && g.anchor != InvalidIndex) {
        const auto a = std::find(g.visible.begin(), g.visible.end(), g.anchor);
        const auto b = std::find(g.visible.begin(), g.visible.end(), index);

        if (a != g.visible.end() && b != g.visible.end()) {
            if (!ctrl) {
                g.marked.clear();
            }
            const auto lo = a < b ? a : b;
            const auto hi = a < b ? b : a;
            for (auto it = lo; it <= hi; ++it) {
                g.marked.insert(*it);
            }
            selectTexture(index);
            return;
        }
    }

    if (ctrl) {
        if (g.marked.count(index) != 0) {
            g.marked.erase(index);
        }
        else {
            g.marked.insert(index);
        }
        g.anchor = index;
        selectTexture(index);
        return;
    }

    selectOnly(index);
}

std::string batchStatus(TextId label, size_t done, size_t missing, size_t failed) {
    std::string text = std::string(tr(g.language, label)) + ": " + std::to_string(done);
    if (missing > 0) {
        text += std::string(" | ") + std::to_string(missing) + " " + tr(g.language, TextId::BatchMissing);
    }
    if (failed > 0) {
        text += std::string(" | ") + std::to_string(failed) + " " + tr(g.language, TextId::BatchFailed);
    }
    return text;
}

std::optional<std::filesystem::path> findReplacementFile(const std::filesystem::path& folder, const std::string& name) {
    static const wchar_t* const extensions[] = {L".png", L".jpg", L".jpeg", L".bmp"};

    for (const wchar_t* extension : extensions) {
        const auto candidate = folder / (widen(name) + extension);
        std::error_code ec;
        if (std::filesystem::is_regular_file(candidate, ec)) {
            return candidate;
        }
    }
    return std::nullopt;
}

void commandReplaceMany() {
    const auto folder = pickFolder(TextId::ReplaceFolderDialog);
    if (!folder) {
        return;
    }

    size_t replaced = 0;
    size_t missing = 0;
    size_t failed = 0;
    size_t affiliates = 0;
    std::string lastError;

    for (size_t index : actionTargets()) {
        if (g.db->isAffiliate(index)) {
            ++affiliates; // affiliates cannot be replaced
            continue;
        }
        const std::string name = g.db->entries()[index].name;
        const auto file = findReplacementFile(*folder, name);
        if (!file) {
            ++missing;
            continue;
        }

        try {
            g.db->replace(index, imageio::LoadRGBA(*file), fileHash(*file));
            ++replaced;
        }
        catch (const std::exception& ex) {
            ++failed;
            lastError = ex.what();
        }
    }

    if (replaced > 0) {
        g.dirty = true;
    }

    rebuildVisible();
    if (g.selected != InvalidIndex && g.selected < g.db->entries().size()) {
        selectTexture(g.selected);
    }

    g.status = batchStatus(TextId::BatchReplaced, replaced, missing, failed);
    if (affiliates > 0) {
        g.status += " | " + std::to_string(affiliates) + " " + tr(g.language, TextId::AffiliateSkipped);
    }
    if (failed > 0) {
        errorBox(lastError);
    }
}

void commandExportMany() {
    const auto folder = pickFolder(TextId::ExportFolderDialog);
    if (!folder) {
        return;
    }

    size_t exported = 0;
    size_t failed = 0;
    std::string lastError;

    for (size_t index : actionTargets()) {
        try {
            const auto image = g.db->decode(index);
            const std::wstring fileName = widen(g.db->entries()[index].name) + L".png";
            imageio::SavePNG(*folder / fileName, image);
            ++exported;
        }
        catch (const std::exception& ex) {
            ++failed;
            lastError = ex.what();
        }
    }

    g.status = batchStatus(TextId::BatchExported, exported, 0, failed);
    if (failed > 0) {
        errorBox(lastError);
    }
}

void commandDeleteMany() {
    const auto targets = actionTargets();
    const std::wstring text = widen(std::to_string(targets.size()) + " " + tr(g.language, TextId::DeleteManyText));
    const std::wstring title = widen(tr(g.language, TextId::DeleteTitle));

    if (MessageBoxW(g.hwnd, text.c_str(), title.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        return;
    }

    for (size_t index : targets) {
        g.db->erase(index);
    }

    g.dirty = true;
    g.marked.clear();
    g.selected = InvalidIndex;
    releasePreview();
    rebuildVisible();

    if (!g.visible.empty()) {
        selectOnly(g.visible.front());
    }

    g.status = batchStatus(TextId::BatchDeleted, targets.size(), 0, 0);
}

void commandReplace() {
    if (!g.db || g.selected == InvalidIndex) {
        return;
    }

    if (actionTargets().size() > 1) {
        commandReplaceMany();
        return;
    }

    if (g.db->isAffiliate(g.selected)) {
        errorBox(std::string(tr(g.language, TextId::AffiliateNoReplace)) + "\n\n" + tr(g.language, TextId::UsesImageOf) + ": " + g.db->affiliateTargetName(g.selected));
        return;
    }

    const wchar_t filter[] = L"Images (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0All files (*.*)\0*.*\0\0";
    const std::wstring title = widen(tr(g.language, TextId::ReplaceDialog));
    const auto path = pickOpen(title.c_str(), filter);

    if (!path) {
        return;
    }

    try {
        g.db->replace(g.selected, imageio::LoadRGBA(*path), fileHash(*path));
        g.dirty = true;

        rebuildVisible();
        selectTexture(g.selected);

        g.status = tr(g.language, TextId::StatusReplaced);
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
    }
}

void commandDropBatch(const std::vector<std::filesystem::path>& paths);
void drawBatchConfirm();
void applyBatch();

void commandAdd(const std::filesystem::path* droppedPath = nullptr) {
    if (!g.db) {
        return;
    }

    std::optional<std::filesystem::path> path;

    if (droppedPath) {
        path = *droppedPath;
    }
    else {
        const wchar_t filter[] = L"Images (*.png;*.jpg;*.jpeg;*.bmp)\0*.png;*.jpg;*.jpeg;*.bmp\0All files (*.*)\0*.*\0\0";
        const std::wstring title = widen(tr(g.language, TextId::AddDialog));
        const auto picked = pickOpenMany(title.c_str(), filter);
        if (picked.size() > 1) {
            commandDropBatch(picked);
            return;
        }
        if (!picked.empty()) {
            path = picked.front();
        }
    }

    if (!path) {
        return;
    }

    try {
        auto image = imageio::LoadRGBA(*path);
        const std::string textureName = narrowUtf8(path->stem().wstring());
        const int existingIndex = g.db->findByName(textureName);
        size_t selectedIndex = 0;

        if (existingIndex >= 0 && g.db->isAffiliate(static_cast<size_t>(existingIndex))) {
            // Affiliates cannot be replaced (it crashes the game): offer to replace the texture they use.
            const int root = g.db->affiliateRootOf(static_cast<size_t>(existingIndex));
            if (root < 0) {
                errorBox(std::string(tr(g.language, TextId::BatchBlockedHint)) + " " + g.db->affiliateTargetName(static_cast<size_t>(existingIndex)));
                return;
            }

            const size_t rootIndex = static_cast<size_t>(root);
            const std::string question = "\"" + textureName + "\" " + tr(g.language, TextId::AffiliateRedirectText) + " \"" +
                                         g.db->entries()[rootIndex].name + "\".\n\n" + tr(g.language, TextId::AffiliateRedirectQuestion);
            const std::wstring title = widen(tr(g.language, TextId::ExistingTitle));
            if (MessageBoxW(g.hwnd, widen(question).c_str(), title.c_str(), MB_YESNO | MB_ICONQUESTION) != IDYES) {
                return;
            }

            g.db->replace(rootIndex, std::move(image), fileHash(*path));
            g.dirty = true;
            rebuildVisible();
            selectTexture(rootIndex);
            g.status = tr(g.language, TextId::StatusReplaced);
            return;
        }

        if (existingIndex >= 0) {
            const std::wstring text = widen(tr(g.language, TextId::ExistingText));
            const std::wstring title = widen(tr(g.language, TextId::ExistingTitle));

            const int result = MessageBoxW(g.hwnd, text.c_str(), title.c_str(), MB_YESNO | MB_ICONQUESTION);

            if (result != IDYES) {
                return;
            }

            selectedIndex = static_cast<size_t>(existingIndex);
            g.db->replace(selectedIndex, std::move(image), fileHash(*path));
        }
        else {
            selectedIndex = g.db->add(textureName, std::move(image), fileHash(*path));
        }

        g.dirty = true;
        rebuildVisible();
        selectTexture(selectedIndex);
        g.status = tr(g.language, TextId::StatusAdded);
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
    }
}

void commandDelete() {
    if (!g.db || g.selected == InvalidIndex) {
        return;
    }

    if (actionTargets().size() > 1) {
        commandDeleteMany();
        return;
    }

    const std::wstring text = widen(tr(g.language, TextId::DeleteText));
    const std::wstring title = widen(tr(g.language, TextId::DeleteTitle));

    const int result = MessageBoxW(g.hwnd, text.c_str(), title.c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2);

    if (result != IDYES) {
        return;
    }

    g.db->erase(g.selected);
    g.dirty = true;
    g.selected = InvalidIndex;

    releasePreview();
    rebuildVisible();

    if (!g.visible.empty()) {
        selectTexture(g.visible.front());
    }

    g.status = tr(g.language, TextId::StatusDeleted);
}

void commandExport() {
    if (!g.db || g.selected == InvalidIndex) {
        return;
    }

    if (actionTargets().size() > 1) {
        commandExportMany();
        return;
    }

    try {
        auto image = g.db->decode(g.selected);
        const std::wstring suggestedName = widen(g.db->entries()[g.selected].name) + L".png";
        const auto outputPath = pickSavePng(suggestedName);

        if (!outputPath) {
            return;
        }

        imageio::SavePNG(*outputPath, image);
        g.status = std::string(tr(g.language, TextId::StatusExported)) + ": " + narrowUtf8(outputPath->wstring());
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
    }
}

// Writes the changes over the database's own files (originals are kept as *.bak), then loads the
// result again so the list matches what is on disk. Search text, sort order and the selected
// texture are kept.
void commandSave() {
    if (!g.db) {
        return;
    }

    const std::filesystem::path txtPath = g.db->sourceTxt();
    std::string selectedName;
    if (g.selected != InvalidIndex && g.selected < g.db->entries().size()) {
        selectedName = g.db->entries()[g.selected].name;
    }
    const std::string search = g.search;

    try {
        g.db->saveInPlace(true);
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
        return;
    }

    try {
        auto database = std::make_unique<texdb::TextureDatabase>(texdb::TextureDatabase::Open(txtPath));
        g.db = std::move(database);
        g.dirty = false;
        g.selected = InvalidIndex;
        g.marked.clear();
        g.anchor = InvalidIndex;
        std::snprintf(g.search, sizeof(g.search), "%s", search.c_str());

        releasePreview();
        rebuildVisible();

        size_t toSelect = g.visible.empty() ? InvalidIndex : g.visible.front();
        for (size_t index : g.visible) {
            if (g.db->entries()[index].name == selectedName) {
                toSelect = index;
                break;
            }
        }
        if (toSelect != InvalidIndex) {
            selectTexture(toSelect);
        }
        g.status = tr(g.language, TextId::StatusSavedInPlace);
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
    }
}

void commandSaveAs() {
    if (!g.db) {
        return;
    }

    const auto folder = pickFolder();
    if (!folder) {
        return;
    }

    try {
        g.db->saveAs(*folder);
        g.dirty = false;
        g.status = std::string(tr(g.language, TextId::StatusSaved)) + ": " + narrowUtf8(folder->wstring());

        const std::wstring title = widen(tr(g.language, TextId::SaveComplete));
        MessageBoxW(g.hwnd, widen(g.status).c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
    }
    catch (const std::exception& ex) {
        errorBox(ex.what());
    }
}

void applyBlackTheme() {
    ImGuiStyle& style = ImGui::GetStyle();

    style.WindowRounding = 0.0f;
    style.ChildRounding = 6.0f;
    style.FrameRounding = 5.0f;
    style.PopupRounding = 5.0f;
    style.ScrollbarRounding = 8.0f;
    style.GrabRounding = 5.0f;

    style.WindowPadding = ImVec2(10.0f, 10.0f);
    style.FramePadding = ImVec2(9.0f, 6.0f);
    style.ItemSpacing = ImVec2(8.0f, 7.0f);
    style.CellPadding = ImVec2(7.0f, 5.0f);

    auto& colors = style.Colors;
    colors[ImGuiCol_WindowBg] = ImVec4(0.035f, 0.039f, 0.047f, 1.0f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.052f, 0.057f, 0.068f, 1.0f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.045f, 0.050f, 0.060f, 1.0f);
    colors[ImGuiCol_Border] = ImVec4(0.15f, 0.17f, 0.20f, 1.0f);
    colors[ImGuiCol_FrameBg] = ImVec4(0.075f, 0.082f, 0.096f, 1.0f);
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.10f, 0.12f, 0.15f, 1.0f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.12f, 0.14f, 0.18f, 1.0f);
    colors[ImGuiCol_Button] = ImVec4(0.075f, 0.082f, 0.096f, 1.0f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.11f, 0.34f, 0.58f, 1.0f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.10f, 0.43f, 0.76f, 1.0f);
    colors[ImGuiCol_Header] = ImVec4(0.08f, 0.20f, 0.34f, 1.0f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.10f, 0.30f, 0.52f, 1.0f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.10f, 0.40f, 0.70f, 1.0f);
    colors[ImGuiCol_CheckMark] = ImVec4(0.16f, 0.57f, 1.0f, 1.0f);
    colors[ImGuiCol_SliderGrab] = ImVec4(0.16f, 0.57f, 1.0f, 1.0f);
    colors[ImGuiCol_SliderGrabActive] = ImVec4(0.28f, 0.67f, 1.0f, 1.0f);
    colors[ImGuiCol_Separator] = ImVec4(0.14f, 0.16f, 0.20f, 1.0f);
    colors[ImGuiCol_TableHeaderBg] = ImVec4(0.065f, 0.072f, 0.085f, 1.0f);
    colors[ImGuiCol_TableRowBgAlt] = ImVec4(1.0f, 1.0f, 1.0f, 0.018f);
    colors[ImGuiCol_Text] = ImVec4(0.93f, 0.94f, 0.96f, 1.0f);
    colors[ImGuiCol_TextDisabled] = ImVec4(0.48f, 0.51f, 0.57f, 1.0f);
}

const char* stateText(size_t index) {
    const auto& entry = g.db->entries()[index];

    if (entry.originalIndex < 0) {
        return tr(g.language, TextId::NewState);
    }

    if (entry.replacement) {
        return tr(g.language, TextId::ModifiedState);
    }

    if (g.db->isAffiliate(index)) {
        return tr(g.language, TextId::AffiliateState);
    }

    return tr(g.language, TextId::OriginalState);
}

void drawChecker(ImDrawList* drawList, ImVec2 position, ImVec2 size) {
    constexpr float tileSize = 16.0f;
    const ImU32 firstColor = IM_COL32(43, 46, 53, 255);
    const ImU32 secondColor = IM_COL32(31, 34, 40, 255);
    const int columns = static_cast<int>(std::ceil(size.x / tileSize));
    const int rows = static_cast<int>(std::ceil(size.y / tileSize));

    drawList->PushClipRect(position, ImVec2(position.x + size.x, position.y + size.y), true);

    for (int y = 0; y < rows; ++y) {
        for (int x = 0; x < columns; ++x) {
            const ImVec2 minPoint(position.x + x * tileSize, position.y + y * tileSize);
            const ImVec2 maxPoint(std::min(minPoint.x + tileSize, position.x + size.x), std::min(minPoint.y + tileSize, position.y + size.y));
            const ImU32 color = ((x + y) & 1) ? firstColor : secondColor;
            drawList->AddRectFilled(minPoint, maxPoint, color);
        }
    }
    drawList->PopClipRect();
}

void drawProperties() {
    if (!g.db || g.selected == InvalidIndex || g.selected >= g.db->entries().size()) {
        ImGui::TextDisabled("%s", tr(g.language, TextId::NoSelection));
        return;
    }

    const auto& entry = g.db->entries()[g.selected];

    auto drawRow = [](const char* label, const std::string& value) {
        ImGui::TextDisabled("%s", label);
        ImGui::SameLine(135.0f);
        ImGui::TextWrapped("%s", value.c_str());
    };

    drawRow(tr(g.language, TextId::Name), entry.name);
    drawRow(tr(g.language, TextId::Dimensions), std::to_string(g.db->widthOf(g.selected)) + " x " + std::to_string(g.db->heightOf(g.selected)));
    drawRow(tr(g.language, TextId::AlphaMode), std::to_string(g.db->alphaModeOf(g.selected)));
    drawRow(tr(g.language, TextId::MipMode), g.db->mipModeOf(g.selected) ? "1" : "0");
    drawRow(tr(g.language, TextId::Affiliate), g.db->isAffiliate(g.selected) ? tr(g.language, TextId::Yes) : tr(g.language, TextId::No));
    drawRow(tr(g.language, TextId::State), stateText(g.selected));

    if (g.db->isAffiliate(g.selected)) {
        // An affiliate has no image of its own: it uses the image of another texture.
        const int target = g.db->affiliateTargetOf(g.selected);
        drawRow(tr(g.language, TextId::UsesImageOf), g.db->affiliateTargetName(g.selected));
        if (target >= 0) {
            ImGui::SameLine();
            if (ImGui::SmallButton((std::string(tr(g.language, TextId::GoTo)) + "##gotoTarget").c_str())) {
                g.pendingGoTo = static_cast<size_t>(target); // after this frame: the preview is already drawn
                return;
            }
        }
    }
    else if (!g.selectedAffiliates.empty()) {
        // Affiliates that use this texture.
        ImGui::TextDisabled("%s (%zu)", tr(g.language, TextId::UsedByAffiliates), g.selectedAffiliates.size());
        constexpr size_t maxShown = 8;
        for (size_t i = 0; i < g.selectedAffiliates.size() && i < maxShown; ++i) {
            const size_t affiliate = g.selectedAffiliates[i];
            if (affiliate >= g.db->entries().size() || g.db->entries()[affiliate].deleted) {
                continue;
            }
            ImGui::PushID(static_cast<int>(affiliate));
            if (ImGui::Selectable(g.db->entries()[affiliate].name.c_str())) {
                ImGui::PopID();
                g.pendingGoTo = affiliate;
                return;
            }
            ImGui::PopID();
        }
        if (g.selectedAffiliates.size() > maxShown) {
            ImGui::TextDisabled("+ %zu %s", g.selectedAffiliates.size() - maxShown, tr(g.language, TextId::AndMore));
        }
    }

    std::string platforms;
    for (const auto& platform : g.db->platforms()) {
        if (!platforms.empty()) {
            platforms += ", ";
        }
        platforms += platform.tag;
    }

    drawRow(tr(g.language, TextId::Platforms), platforms);
    drawRow(tr(g.language, TextId::PreviewSource), g.previewSource.empty() ? "-" : g.previewSource);

    ImGui::SeparatorText(tr(g.language, TextId::TxtRow));
    ImGui::PushTextWrapPos();
    ImGui::TextUnformatted(entry.line.c_str());
    ImGui::PopTextWrapPos();
}

void drawPreview() {
    if (!g.preview || !g.previewSrv) {
        const TextId message = g.db ? TextId::NoSelection : TextId::OpenHint;
        ImGui::TextDisabled("%s", tr(g.language, message));
        return;
    }

    ImGui::Checkbox(tr(g.language, TextId::Fit), &g.fitPreview);
    ImGui::SameLine();

    if (ImGui::Button(tr(g.language, TextId::ActualSize))) {
        g.fitPreview = false;
        g.zoom = 1.0f;
    }

    if (!g.fitPreview) {
        ImGui::SameLine();
        ImGui::SetNextItemWidth(150.0f);
        ImGui::SliderFloat(tr(g.language, TextId::Zoom), &g.zoom, 0.1f, 8.0f, "%.2fx", ImGuiSliderFlags_Logarithmic);
    }

    ImGui::Separator();
    ImGui::BeginChild("##preview_scroll", ImVec2(0.0f, 0.0f), false, ImGuiWindowFlags_HorizontalScrollbar);

    const ImVec2 available = ImGui::GetContentRegionAvail();
    float scale = g.zoom;

    if (g.fitPreview) {
        const float scaleX = available.x / static_cast<float>(g.preview->width);
        const float scaleY = available.y / static_cast<float>(g.preview->height);
        scale = std::min(scaleX, scaleY);
    }

    scale = std::clamp(scale, 0.01f, 8.0f);
    const ImVec2 imageSize(g.preview->width * scale, g.preview->height * scale);

    if (g.fitPreview) {
        if (imageSize.x < available.x) {
            const float offsetX = (available.x - imageSize.x) * 0.5f;
            ImGui::SetCursorPosX(ImGui::GetCursorPosX() + offsetX);
        }

        if (imageSize.y < available.y) {
            const float offsetY = (available.y - imageSize.y) * 0.5f;
            ImGui::SetCursorPosY(ImGui::GetCursorPosY() + offsetY);
        }
    }

    const ImVec2 imagePosition = ImGui::GetCursorScreenPos();
    drawChecker(ImGui::GetWindowDrawList(), imagePosition, imageSize);

    ImGui::Image(ImTextureRef(reinterpret_cast<ImTextureID>(g.previewSrv.Get())), imageSize);

    const ImGuiIO& io = ImGui::GetIO();
    if (ImGui::IsItemHovered() &&
        !g.fitPreview &&
        io.KeyCtrl &&
        std::abs(io.MouseWheel) > 0.0f) {
        const float wheelScale = io.MouseWheel > 0.0f ? 1.12f : 0.89f;
        g.zoom = std::clamp(g.zoom * wheelScale, 0.1f, 8.0f);
    }

    ImGui::EndChild();
}

void drawMenuBar() {
    if (!ImGui::BeginMenuBar()) {
        return;
    }

    if (ImGui::BeginMenu(tr(g.language, TextId::File))) {
        if (ImGui::MenuItem(tr(g.language, TextId::Open), "Ctrl+O")) {
            commandOpen();
        }

        if (ImGui::MenuItem(tr(g.language, TextId::Save), "Ctrl+S", false, g.db != nullptr)) {
            commandSave();
        }

        if (ImGui::MenuItem(tr(g.language, TextId::SaveAs), "Ctrl+Shift+S", false, g.db != nullptr)) {
            commandSaveAs();
        }

        ImGui::Separator();

        if (ImGui::MenuItem(tr(g.language, TextId::Exit))) {
            PostMessageW(g.hwnd, WM_CLOSE, 0, 0);
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu(tr(g.language, TextId::Texture))) {
        const bool hasSelection = g.db && g.selected != InvalidIndex;

        if (ImGui::MenuItem(tr(g.language, TextId::Replace), "Ctrl+R", false, hasSelection)) {
            commandReplace();
        }
        if (ImGui::MenuItem(tr(g.language, TextId::Add), "Ctrl+I", false, g.db != nullptr)) {
            commandAdd();
        }
        if (ImGui::MenuItem(tr(g.language, TextId::Export), "Ctrl+E", false, hasSelection)) {
            commandExport();
        }
        if (ImGui::MenuItem(tr(g.language, TextId::Delete), "Del", false, hasSelection)) {
            commandDelete();
        }

        ImGui::Separator();

        if (ImGui::MenuItem(tr(g.language, TextId::SelectAll), "Ctrl+A", false, g.db != nullptr)) {
            selectAllVisible();
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu(tr(g.language, TextId::Language))) {
        if (ImGui::MenuItem(tr(g.language, TextId::English), nullptr, g.language == Language::English)) {
            g.language = Language::English;
        }

        if (ImGui::MenuItem(tr(g.language, TextId::Russian), nullptr, g.language == Language::Russian)) {
            g.language = Language::Russian;
        }

        ImGui::EndMenu();
    }

    if (ImGui::BeginMenu("?")) {
        if (ImGui::MenuItem(tr(g.language, TextId::About))) {
            const std::wstring text = widen(tr(g.language, TextId::AboutText));
            const std::wstring title = widen(tr(g.language, TextId::About));
            MessageBoxW(g.hwnd, text.c_str(), title.c_str(), MB_OK | MB_ICONINFORMATION);
        }

        ImGui::EndMenu();
    }

    ImGui::EndMenuBar();
}

void drawTextureTable(ImVec2 tableSize) {
    constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_Sortable | ImGuiTableFlags_SortTristate | ImGuiTableFlags_SizingStretchProp;

    if (!ImGui::BeginTable("##textures", 4, tableFlags, tableSize)) {
        return;
    }

    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn(tr(g.language, TextId::Name), ImGuiTableColumnFlags_WidthStretch, 2.1f);
    ImGui::TableSetupColumn(tr(g.language, TextId::Size), 0, 0.9f);
    ImGui::TableSetupColumn(tr(g.language, TextId::Alpha), 0, 0.5f);
    ImGui::TableSetupColumn(tr(g.language, TextId::State), 0, 0.9f);
    ImGui::TableHeadersRow();

    // Clicking a header orders the list by that column (click again: reverse, third click:
    // back to database order). Only the displayed order changes.
    if (ImGuiTableSortSpecs* sortSpecs = ImGui::TableGetSortSpecs(); sortSpecs && sortSpecs->SpecsDirty) {
        texdb::ListSortKey key = texdb::ListSortKey::None;
        bool ascending = true;
        if (sortSpecs->SpecsCount > 0) {
            switch (sortSpecs->Specs[0].ColumnIndex) {
            case 0: key = texdb::ListSortKey::Name; break;
            case 1: key = texdb::ListSortKey::Size; break;
            case 2: key = texdb::ListSortKey::Alpha; break;
            case 3: key = texdb::ListSortKey::State; break;
            default: break;
            }
            ascending = sortSpecs->Specs[0].SortDirection != ImGuiSortDirection_Descending;
        }
        g.sortKey = key;
        g.sortAscending = ascending;
        if (g.db) {
            g.db->sortIndices(g.visible, g.sortKey, g.sortAscending);
        }
        sortSpecs->SpecsDirty = false;
    }

    if (g.db) {
        // Only the rows that are actually on screen are submitted. Submitting every row of a big
        // database each frame (and reading its TXT properties) is what made large databases crawl.
        ImGuiListClipper clipper;
        clipper.Begin(static_cast<int>(g.visible.size()));
        if (g.scrollToSelected) {
            // make sure the row we want to scroll to is submitted even when it is off screen
            const auto it = std::find(g.visible.begin(), g.visible.end(), g.selected);
            if (it != g.visible.end()) {
                clipper.IncludeItemByIndex(static_cast<int>(it - g.visible.begin()));
            }
        }
        while (clipper.Step()) {
            for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
                const size_t index = g.visible[static_cast<size_t>(row)];
                const auto& entry = g.db->entries()[index];

                ImGui::TableNextRow();
                if (g.scrollToSelected && index == g.selected) {
                    ImGui::SetScrollHereY(0.5f);
                    g.scrollToSelected = false;
                }
                ImGui::TableSetColumnIndex(0);
                ImGui::PushID(static_cast<int>(index));
                if (ImGui::Selectable(entry.name.c_str(), g.marked.count(index) != 0, ImGuiSelectableFlags_SpanAllColumns)) {
                    const ImGuiIO& io = ImGui::GetIO();
                    handleRowClick(index, io.KeyCtrl, io.KeyShift);
                }
                ImGui::PopID();

                ImGui::TableSetColumnIndex(1);
                ImGui::Text("%u x %u", g.db->widthOf(index), g.db->heightOf(index));
                ImGui::TableSetColumnIndex(2);
                ImGui::Text("%d", g.db->alphaModeOf(index));
                ImGui::TableSetColumnIndex(3);
                ImGui::TextUnformatted(stateText(index));
            }
        }
    }
    ImGui::EndTable();
}

void drawTextureActions() {
    const bool hasSelection = g.db && g.selected != InvalidIndex;

    ImGui::BeginDisabled(!hasSelection);

    if (ImGui::Button(tr(g.language, TextId::Replace))) {
        commandReplace();
    }

    ImGui::SameLine();
    if (ImGui::Button(tr(g.language, TextId::Export))) {
        commandExport();
    }

    ImGui::SameLine();
    if (ImGui::Button(tr(g.language, TextId::Delete))) {
        commandDelete();
    }

    ImGui::EndDisabled();

    ImGui::SameLine();
    ImGui::BeginDisabled(!g.db);

    if (ImGui::Button(tr(g.language, TextId::Add))) {
        commandAdd();
    }

    ImGui::EndDisabled();
}

void drawUI() {
    // Changes that replace the preview texture run here, before anything is drawn this frame.
    if (g.applyBatchRequested) {
        g.applyBatchRequested = false;
        applyBatch();
    }
    if (g.pendingGoTo != InvalidIndex) {
        const size_t target = g.pendingGoTo;
        g.pendingGoTo = InvalidIndex;
        goToTexture(target);
    }

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos);
    ImGui::SetNextWindowSize(viewport->WorkSize);

    const ImGuiWindowFlags windowFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_MenuBar;

    ImGui::Begin("##main", nullptr, windowFlags);
    drawMenuBar();

    constexpr float statusHeight = 28.0f;
    const ImVec2 available = ImGui::GetContentRegionAvail();
    const float bodyHeight = std::max(100.0f, available.y - statusHeight - 6.0f);

    const float leftWidth = std::clamp(available.x * 0.34f, 330.0f, 520.0f);
    const float rightWidth = std::clamp(available.x * 0.25f, 280.0f, 390.0f);
    const float centerWidth = std::max(260.0f, available.x - leftWidth - rightWidth - 16.0f);

    ImGui::BeginChild("##left", ImVec2(leftWidth, bodyHeight), true);

    if (ImGui::Button(tr(g.language, TextId::Open))) {
        commandOpen();
    }

    ImGui::SameLine();
    if (ImGui::Button(tr(g.language, TextId::Save)) && g.db) {
        commandSave();
    }

    ImGui::SameLine();
    if (ImGui::Button(tr(g.language, TextId::SaveAs)) && g.db) {
        commandSaveAs();
    }

    ImGui::SetNextItemWidth(-1.0f);
    if (ImGui::InputTextWithHint("##search", tr(g.language, TextId::Search), g.search, sizeof(g.search))) {
        rebuildVisible();
    }

    constexpr float buttonsHeight = 38.0f;
    const ImVec2 tableSize(0.0f, ImGui::GetContentRegionAvail().y - buttonsHeight);

    drawTextureTable(tableSize);
    drawTextureActions();

    ImGui::EndChild();
    ImGui::SameLine();

    ImGui::BeginChild("##center", ImVec2(centerWidth, bodyHeight), true);
    ImGui::SeparatorText(tr(g.language, TextId::Preview));
    drawPreview();
    ImGui::EndChild();

    ImGui::SameLine();

    ImGui::BeginChild("##right", ImVec2(0.0f, bodyHeight), true);
    ImGui::SeparatorText(tr(g.language, TextId::Properties));
    drawProperties();
    ImGui::EndChild();

    ImGui::Separator();
    if (g.marked.size() > 1) {
        ImGui::TextDisabled("%zu %s  |  %s", g.marked.size(), tr(g.language, TextId::SelectedCount), g.status.c_str());
    }
    else {
        ImGui::TextDisabled("%s", g.status.c_str());
    }
    drawBatchConfirm();
    ImGui::End();
}

void createRenderTarget() {
    ComPtr<ID3D11Texture2D> backBuffer;

    if (SUCCEEDED(g_swapChain->GetBuffer(0, IID_PPV_ARGS(&backBuffer)))) {
        g_device->CreateRenderTargetView(backBuffer.Get(), nullptr, &g_rtv);
    }
}

void cleanupRenderTarget() {
    g_rtv.Reset();
}

bool createDevice(HWND hwnd) {
    DXGI_SWAP_CHAIN_DESC swapChainDesc{};
    swapChainDesc.BufferCount = 2;
    swapChainDesc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    swapChainDesc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    swapChainDesc.OutputWindow = hwnd;
    swapChainDesc.SampleDesc.Count = 1;
    swapChainDesc.Windowed = TRUE;
    swapChainDesc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    const D3D_FEATURE_LEVEL featureLevels[] = {
        D3D_FEATURE_LEVEL_11_0,
        D3D_FEATURE_LEVEL_10_0
    };
    D3D_FEATURE_LEVEL selectedFeatureLevel{};

    const HRESULT result = D3D11CreateDeviceAndSwapChain(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, featureLevels, static_cast<UINT>(std::size(featureLevels)), D3D11_SDK_VERSION, &swapChainDesc, &g_swapChain, &g_device, &selectedFeatureLevel, &g_context);

    if (FAILED(result)) {
        return false;
    }

    createRenderTarget();
    return true;
}

std::wstring lowerWide(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t ch) { return static_cast<wchar_t>(towlower(ch)); });
    return text;
}

bool isImageExtension(const std::wstring& extension) {
    return extension == L".png" || extension == L".jpg" || extension == L".jpeg" || extension == L".bmp";
}

// Several files dropped at once: files whose name matches an existing texture replace it,
// the others are added. Asks once for the whole batch, showing both counts.
// Collects the files of a bulk add/replace and asks the user to confirm them in a list that
// shows which textures get replaced and which are new. Nothing changes until "Apply".
void commandDropBatch(const std::vector<std::filesystem::path>& paths) {
    if (!g.db || g.batchActive) {
        return;
    }

    // One file per texture name; if the same name arrives twice, the last one wins.
    std::map<std::string, std::filesystem::path> files;
    size_t ignored = 0;

    for (const auto& path : paths) {
        if (!isImageExtension(lowerWide(path.extension().wstring()))) {
            ++ignored;
            continue;
        }
        files[narrowUtf8(path.stem().wstring())] = path;
    }

    if (files.empty()) {
        g.status = tr(g.language, TextId::DropNoImages);
        return;
    }

    g.batchItems.clear();
    for (const auto& [name, path] : files) {
        BatchItem item;
        item.name = name;
        item.path = path;
        item.targetName = name;
        int existing = g.db->findByName(name);
        if (existing >= 0 && g.db->isAffiliate(static_cast<size_t>(existing))) {
            // Affiliates cannot be replaced (it crashes the game). The texture they use is replaced instead.
            const int root = g.db->affiliateRootOf(static_cast<size_t>(existing));
            if (root >= 0) {
                item.viaAffiliate = true;
                item.targetName = g.db->entries()[static_cast<size_t>(root)].name;
                existing = root;
            }
            else {
                item.blocked = true; // dangling affiliate: nothing to replace
                item.include = false;
                item.targetName = g.db->affiliateTargetName(static_cast<size_t>(existing));
                existing = -1;
                item.replaces = true;
            }
        }
        item.replaces = item.replaces || existing >= 0;
        if (existing >= 0) {
            item.currentWidth = g.db->widthOf(static_cast<size_t>(existing));
            item.currentHeight = g.db->heightOf(static_cast<size_t>(existing));
        }
        if (const auto size = imageio::ReadSize(path)) {
            item.newWidth = size->first;
            item.newHeight = size->second;
        }
        g.batchItems.push_back(std::move(item));
    }
    // Two files must not replace the same texture (e.g. "smoke" and its affiliate "smokeII_3"):
    // a file named exactly like the texture wins, otherwise the first one by name.
    {
        std::map<std::string, size_t> winner;
        for (size_t i = 0; i < g.batchItems.size(); ++i) {
            const BatchItem& item = g.batchItems[i];
            if (item.blocked || !item.replaces) {
                continue;
            }
            const auto it = winner.find(item.targetName);
            if (it == winner.end() || (g.batchItems[it->second].viaAffiliate && !item.viaAffiliate)) {
                winner[item.targetName] = i;
            }
        }
        for (size_t i = 0; i < g.batchItems.size(); ++i) {
            BatchItem& item = g.batchItems[i];
            if (item.blocked || !item.replaces) {
                continue;
            }
            if (winner[item.targetName] != i) {
                item.blocked = true;
                item.blockedDuplicate = true;
                item.include = false;
            }
        }
    }

    // Same wording and order idea as the main list: replaced textures first, then new ones.
    // Blocked files come last.
    const auto rank = [](const BatchItem& item) { return item.blocked ? 2 : (item.replaces ? 0 : 1); };
    std::stable_sort(g.batchItems.begin(), g.batchItems.end(),
                     [&rank](const BatchItem& a, const BatchItem& b) { return rank(a) < rank(b); });
    g.batchIgnored = ignored;
    g.batchActive = true;
    g.batchOpenRequested = true;
}

void cancelBatch() {
    g.batchItems.clear();
    g.batchIgnored = 0;
    g.batchActive = false;
}

// Applies the confirmed (ticked) entries of the pending bulk add/replace.
void applyBatch() {
    if (!g.db) {
        cancelBatch();
        return;
    }

    const size_t ignored = g.batchIgnored;
    size_t replaced = 0;
    size_t added = 0;
    size_t failed = 0;
    size_t lastIndex = InvalidIndex;
    std::string lastError;

    size_t blocked = 0;
    size_t viaAffiliate = 0;
    for (const auto& item : g.batchItems) {
        if (item.blocked) {
            ++blocked;
            continue;
        }
        if (!item.include) {
            continue;
        }
        try {
            auto image = imageio::LoadRGBA(item.path);
            const int existing = g.db->findByName(item.targetName);

            if (existing >= 0) {
                g.db->replace(static_cast<size_t>(existing), std::move(image), fileHash(item.path));
                lastIndex = static_cast<size_t>(existing);
                ++replaced;
                if (item.viaAffiliate) {
                    ++viaAffiliate;
                }
            }
            else {
                lastIndex = g.db->add(item.name, std::move(image), fileHash(item.path));
                ++added;
            }
        }
        catch (const std::exception& ex) {
            ++failed;
            lastError = ex.what();
        }
    }
    cancelBatch();

    if (replaced + added > 0) {
        g.dirty = true;
    }

    rebuildVisible();
    if (lastIndex != InvalidIndex) {
        selectOnly(lastIndex);
    }

    std::string status = std::string(tr(g.language, TextId::BatchReplaced)) + ": " + std::to_string(replaced) +
                         " | " + tr(g.language, TextId::DropAdded) + ": " + std::to_string(added);
    if (ignored > 0) {
        status += " | " + std::to_string(ignored) + " " + tr(g.language, TextId::DropIgnored);
    }
    if (viaAffiliate > 0) {
        status += " | " + std::to_string(viaAffiliate) + " " + tr(g.language, TextId::AffiliateRedirected);
    }
    if (blocked > 0) {
        status += " | " + std::to_string(blocked) + " " + tr(g.language, TextId::AffiliateSkipped);
    }
    if (failed > 0) {
        status += " | " + std::to_string(failed) + " " + tr(g.language, TextId::BatchFailed);
    }
    g.status = status;

    if (failed > 0) {
        errorBox(lastError);
    }
}

// Same table style as the texture list: Name / Size / State, header row stays in place.
void drawBatchTable(ImVec2 tableSize) {
    constexpr ImGuiTableFlags tableFlags = ImGuiTableFlags_RowBg | ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_ScrollY | ImGuiTableFlags_Resizable | ImGuiTableFlags_SizingStretchProp;

    if (!ImGui::BeginTable("##batchtable", 4, tableFlags, tableSize)) {
        return;
    }

    ImGui::TableSetupScrollFreeze(0, 1);
    ImGui::TableSetupColumn("##batchinclude", ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoHeaderLabel | ImGuiTableColumnFlags_NoResize, 30.0f);
    ImGui::TableSetupColumn(tr(g.language, TextId::Name), ImGuiTableColumnFlags_WidthStretch, 2.1f);
    ImGui::TableSetupColumn(tr(g.language, TextId::Size), 0, 1.6f);
    ImGui::TableSetupColumn(tr(g.language, TextId::State), 0, 0.9f);
    ImGui::TableHeadersRow();

    ImGuiListClipper clipper;
    clipper.Begin(static_cast<int>(g.batchItems.size()));
    while (clipper.Step()) {
        for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
            const size_t i = static_cast<size_t>(row);
            BatchItem& item = g.batchItems[i];

            ImGui::TableNextRow();
            ImGui::PushID(static_cast<int>(i));

            ImGui::TableSetColumnIndex(0);
            ImGui::BeginDisabled(item.blocked);
            ImGui::Checkbox("##batchrow", &item.include);
            ImGui::EndDisabled();

            ImGui::TableSetColumnIndex(1);
            const std::string nameText = item.viaAffiliate ? item.name + "  >  " + item.targetName : item.name;
            ImGui::TextUnformatted(nameText.c_str());
            if (ImGui::IsItemHovered()) {
                std::string tip;
                if (item.blockedDuplicate) {
                    tip = std::string(tr(g.language, TextId::BatchDuplicateHint)) + " " + item.targetName;
                }
                else if (item.blocked) {
                    tip = std::string(tr(g.language, TextId::BatchBlockedHint)) + " " + item.targetName;
                }
                else if (item.viaAffiliate) {
                    tip = std::string(tr(g.language, TextId::BatchViaTip)) + " " + item.targetName;
                }
                else {
                    tip = narrowUtf8(item.path.wstring());
                }
                ImGui::SetTooltip("%s", tip.c_str());
            }

            ImGui::TableSetColumnIndex(2);
            std::string sizeText = item.newWidth != 0 ? std::to_string(item.newWidth) + " x " + std::to_string(item.newHeight) : "?";
            const bool differs = item.replaces && !item.blocked && item.newWidth != 0 &&
                                 (item.newWidth != item.currentWidth || item.newHeight != item.currentHeight);
            if (differs) {
                sizeText = std::to_string(item.currentWidth) + " x " + std::to_string(item.currentHeight) + "  >  " + sizeText + " *";
            }
            ImGui::TextUnformatted(sizeText.c_str());
            if (differs && ImGui::IsItemHovered()) {
                ImGui::SetTooltip("%s", tr(g.language, TextId::BatchSizeDiffers));
            }

            ImGui::TableSetColumnIndex(3);
            ImGui::TextUnformatted(item.blocked ? tr(g.language, TextId::BatchBlocked)
                                                : (item.viaAffiliate ? tr(g.language, TextId::BatchViaAffiliate)
                                                                     : (item.replaces ? tr(g.language, TextId::ModifiedState) : tr(g.language, TextId::NewState))));

            ImGui::PopID();
        }
    }

    ImGui::EndTable();
}

// Confirmation window for a bulk add/replace. Built like the main window's panels: a section
// header, the same list table, plain buttons.
void drawBatchConfirm() {
    const std::string popupId = std::string(tr(g.language, TextId::DropConfirmTitle)) + "###BatchConfirm";
    if (g.batchOpenRequested) {
        ImGui::OpenPopup(popupId.c_str());
        g.batchOpenRequested = false;
    }
    if (!g.batchActive) {
        return;
    }

    const ImGuiViewport* viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSize(ImVec2(std::min(760.0f, viewport->Size.x * 0.92f), std::min(540.0f, viewport->Size.y * 0.88f)), ImGuiCond_Appearing);

    ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, ImVec4(0.0f, 0.0f, 0.0f, 0.55f));
    const ImGuiWindowFlags flags = ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;
    const bool visible = ImGui::BeginPopupModal(popupId.c_str(), nullptr, flags);
    ImGui::PopStyleColor();
    if (!visible) {
        cancelBatch();
        return;
    }

    size_t replaceCount = 0;
    size_t newCount = 0;
    size_t blockedCount = 0;
    for (const auto& item : g.batchItems) {
        if (item.blocked) {
            ++blockedCount;
        }
        else if (item.include) {
            (item.replaces ? replaceCount : newCount) += 1;
        }
    }

    ImGui::SeparatorText(tr(g.language, TextId::DropConfirmTitle));

    std::string summary = std::string(tr(g.language, TextId::BatchWillReplace)) + ": " + std::to_string(replaceCount) +
                          "  |  " + tr(g.language, TextId::BatchWillAdd) + ": " + std::to_string(newCount);
    if (blockedCount > 0) {
        summary += "  |  " + std::string(tr(g.language, TextId::BatchBlocked)) + ": " + std::to_string(blockedCount);
    }
    if (g.batchIgnored > 0) {
        summary += "  |  " + std::to_string(g.batchIgnored) + " " + tr(g.language, TextId::DropIgnored);
    }
    ImGui::TextDisabled("%s", summary.c_str());

    constexpr float buttonsHeight = 38.0f;
    drawBatchTable(ImVec2(0.0f, ImGui::GetContentRegionAvail().y - buttonsHeight));

    ImGui::BeginDisabled(replaceCount + newCount == 0);
    const std::string applyLabel = std::string(tr(g.language, TextId::BatchApply)) + " (" + std::to_string(replaceCount + newCount) + ")";
    const bool apply = ImGui::Button(applyLabel.c_str());
    ImGui::EndDisabled();
    ImGui::SameLine();
    const bool cancel = ImGui::Button(tr(g.language, TextId::BatchCancel)) || ImGui::IsKeyPressed(ImGuiKey_Escape);
    ImGui::SameLine();
    ImGui::TextDisabled("%s", tr(g.language, TextId::BatchRowHint));

    if (apply || cancel) {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();

    if (apply) {
        g.applyBatchRequested = true; // applied at the start of the next frame (see drawUI)
    }
    else if (cancel) {
        cancelBatch();
    }
}

void handleDropFiles(WPARAM wParam) {
    HDROP drop = reinterpret_cast<HDROP>(wParam);
    const UINT count = DragQueryFileW(drop, 0xFFFFFFFF, nullptr, 0);

    std::vector<std::filesystem::path> paths;
    for (UINT index = 0; index < count; ++index) {
        wchar_t pathBuffer[32768]{};
        if (DragQueryFileW(drop, index, pathBuffer, static_cast<UINT>(std::size(pathBuffer)))) {
            paths.emplace_back(pathBuffer);
        }
    }
    DragFinish(drop);

    if (paths.empty() || g.batchActive) {
        return; // nothing dropped, or the bulk confirmation window is open
    }

    if (paths.size() == 1) {
        const auto& path = paths.front();
        if (lowerWide(path.extension().wstring()) == L".txt") {
            openDatabase(path);
        }
        else if (g.db) {
            commandAdd(&path);
        }
        return;
    }

    if (g.db) {
        commandDropBatch(paths);
    }
}

bool handleShortcut(WPARAM key) {
    if (g.batchActive) {
        return false; // the confirmation window is modal
    }
    const bool ctrlPressed = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shiftPressed = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

    if (ctrlPressed && key == 'O') {
        commandOpen();
        return true;
    }
    if (ctrlPressed && key == 'R') {
        commandReplace();
        return true;
    }
    if (ctrlPressed && key == 'I') {
        commandAdd();
        return true;
    }
    if (ctrlPressed && key == 'E') {
        commandExport();
        return true;
    }
    if (ctrlPressed && shiftPressed && key == 'S') {
        commandSaveAs();
        return true;
    }
    if (ctrlPressed && !shiftPressed && key == 'S') {
        commandSave();
        return true;
    }
    if (ctrlPressed && key == 'A' && !ImGui::GetIO().WantTextInput) {
        selectAllVisible();
        return true;
    }
    if (key == VK_DELETE && !ImGui::GetIO().WantTextInput) {
        commandDelete();
        return true;
    }

    return false;
}

LRESULT WINAPI wndProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hwnd, message, wParam, lParam)) {
        return true;
    }

    switch (message) {
    case WM_SIZE:
        if (g_device && wParam != SIZE_MINIMIZED) {
            cleanupRenderTarget();
            g_swapChain->ResizeBuffers(0, LOWORD(lParam), HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
            createRenderTarget();
        }
        return 0;

    case WM_SYSCOMMAND:
        if ((wParam & 0xfff0) == SC_KEYMENU) {
            return 0;
        }
        break;

    case WM_KEYDOWN:
        if (handleShortcut(wParam)) {
            return 0;
        }
        break;

    case WM_DROPFILES:
        handleDropFiles(wParam);
        return 0;

    case WM_CLOSE:
        if (!confirmDiscard()) {
            return 0;
        }
        DestroyWindow(hwnd);
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, message, wParam, lParam);
}

void loadFonts() {
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    io.IniFilename = nullptr;

    ImFontConfig fontConfig{};
    fontConfig.OversampleH = 3;
    fontConfig.OversampleV = 2;
    fontConfig.PixelSnapH = false;

    ImFont* font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\segoeui.ttf", 17.0f, &fontConfig, io.Fonts->GetGlyphRangesCyrillic());

    if (!font) {
        io.Fonts->AddFontDefault();
    }
}

void openCommandLineDatabase(PWSTR commandLine) {
    if (!commandLine || !*commandLine) {
        return;
    }

    std::wstring path = commandLine;

    if (path.size() > 1 && path.front() == L'\"' && path.back() == L'\"') {
        path = path.substr(1, path.size() - 2);
    }

    if (std::filesystem::exists(path)) {
        openDatabase(path);
    }
}

void renderFrame() {
    ImGui_ImplDX11_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();

    drawUI();

    ImGui::Render();

    const float clearColor[4] = {
        0.025f,
        0.028f,
        0.034f,
        1.0f
    };

    g_context->OMSetRenderTargets(1, g_rtv.GetAddressOf(), nullptr);
    g_context->ClearRenderTargetView(g_rtv.Get(), clearColor);
    ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
    g_swapChain->Present(1, 0);
}

void shutdownApplication(HINSTANCE instance, HRESULT comResult) {
    releasePreview();

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    cleanupRenderTarget();
    g_swapChain.Reset();
    g_context.Reset();
    g_device.Reset();

    if (IsWindow(g.hwnd)) {
        DestroyWindow(g.hwnd);
    }

    UnregisterClassW(WindowClass, instance);

    if (SUCCEEDED(comResult)) {
        CoUninitialize();
    }
}

} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR commandLine, int showCommand) {
    const HRESULT comResult = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    WNDCLASSEXW windowClass{sizeof(windowClass)};
    windowClass.style = CS_CLASSDC;
    windowClass.lpfnWndProc = wndProc;
    windowClass.hInstance = instance;
    windowClass.lpszClassName = WindowClass;
    windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
    windowClass.hIcon = LoadIcon(nullptr, IDI_APPLICATION);

    RegisterClassExW(&windowClass);

    g.hwnd = CreateWindowExW(0, WindowClass, L"TexDB Editor", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 1480, 900, nullptr, nullptr, instance, nullptr);

    if (!g.hwnd || !createDevice(g.hwnd)) {
        return 1;
    }

    DragAcceptFiles(g.hwnd, TRUE);
    ShowWindow(g.hwnd, showCommand);
    UpdateWindow(g.hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    loadFonts();
    applyBlackTheme();

    ImGui_ImplWin32_Init(g.hwnd);
    ImGui_ImplDX11_Init(g_device.Get(), g_context.Get());

    openCommandLineDatabase(commandLine);

    bool done = false;
    while (!done) {
        MSG message{};

        while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);

            if (message.message == WM_QUIT) {
                done = true;
            }
        }

        if (done) {
            break;
        }

        renderFrame();
    }

    shutdownApplication(instance, comResult);
    return 0;
}
