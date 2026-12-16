#include "ui/accessibility/uia_provider.h"

#include <objbase.h>
#include <UIAutomation.h>
#include <UIAutomationCoreApi.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <optional>
#include <unordered_map>

namespace uf::ui {
namespace {

VARIANT StringVariant(const std::wstring& value) {
    VARIANT variant;
    VariantInit(&variant);
    variant.vt = VT_BSTR;
    variant.bstrVal = SysAllocString(value.c_str());
    return variant;
}

VARIANT IntVariant(int value) {
    VARIANT variant;
    VariantInit(&variant);
    variant.vt = VT_I4;
    variant.lVal = value;
    return variant;
}

VARIANT BoolVariant(bool value) {
    VARIANT variant;
    VariantInit(&variant);
    variant.vt = VT_BOOL;
    variant.boolVal = value ? VARIANT_TRUE : VARIANT_FALSE;
    return variant;
}

VARIANT DoubleVariant(double value) {
    VARIANT variant;
    VariantInit(&variant);
    variant.vt = VT_R8;
    variant.dblVal = value;
    return variant;
}

SAFEARRAY* CreateIntArray(const int* values, ULONG count) {
    SAFEARRAY* array = SafeArrayCreateVector(VT_I4, 0, count);
    if (array == nullptr) {
        return nullptr;
    }
    for (ULONG index = 0; index < count; ++index) {
        LONG position = static_cast<LONG>(index);
        SafeArrayPutElement(array, &position, const_cast<int*>(&values[index]));
    }
    return array;
}

VARIANT RectVariant(const RECT& rect) {
    VARIANT variant;
    VariantInit(&variant);
    SAFEARRAY* array = SafeArrayCreateVector(VT_R8, 0, 4);
    if (array == nullptr) {
        return variant;
    }
    const double values[4] = {
        static_cast<double>(rect.left),
        static_cast<double>(rect.top),
        static_cast<double>(rect.right - rect.left),
        static_cast<double>(rect.bottom - rect.top),
    };
    for (LONG index = 0; index < 4; ++index) {
        SafeArrayPutElement(array, &index, const_cast<double*>(&values[index]));
    }
    variant.vt = VT_ARRAY | VT_R8;
    variant.parray = array;
    return variant;
}

UiaRect ToUiaRect(const RECT& rect) {
    return UiaRect{ static_cast<double>(rect.left), static_cast<double>(rect.top),
                    static_cast<double>(rect.right - rect.left),
                    static_cast<double>(rect.bottom - rect.top) };
}

CONTROLTYPEID ControlTypeFor(UiaRole role) {
    switch (role) {
    case UiaRole::Button:
    case UiaRole::Toggle:
        return UIA_ButtonControlTypeId;
    case UiaRole::Slider:
        return UIA_SliderControlTypeId;
    case UiaRole::TabItem:
        return UIA_TabItemControlTypeId;
    case UiaRole::ListItem:
        return UIA_ListItemControlTypeId;
    case UiaRole::Text:
        return UIA_TextControlTypeId;
    case UiaRole::Scroll:
        return UIA_ListControlTypeId;
    case UiaRole::Edit:
        return UIA_EditControlTypeId;
    case UiaRole::MenuItem:
        return UIA_MenuItemControlTypeId;
    case UiaRole::Pane:
        break;
    }
    return UIA_PaneControlTypeId;
}

std::wstring KeyText(std::wstring_view key) {
    return std::wstring(key);
}

struct ProviderImpl;

class RootProvider final : public IRawElementProviderSimple,
                           public IRawElementProviderFragment,
                           public IRawElementProviderFragmentRoot {
public:
    RootProvider(std::shared_ptr<ProviderImpl> owner, HWND window);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** result) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* options) override;
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** result) override;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* result) override;
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(
        IRawElementProviderSimple** result) override;

    HRESULT STDMETHODCALLTYPE get_FragmentRoot(
        IRawElementProviderFragmentRoot** result) override;
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** result) override;
    HRESULT STDMETHODCALLTYPE SetFocus() override;
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* result) override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** result) override;
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction,
                                       IRawElementProviderFragment** result) override;

    HRESULT STDMETHODCALLTYPE ElementProviderFromPoint(
        double x, double y, IRawElementProviderFragment** result) override;
    HRESULT STDMETHODCALLTYPE GetFocus(IRawElementProviderFragment** result) override;

private:
    RECT Bounds() const;

    std::atomic<ULONG> references_{ 1 };
    std::shared_ptr<ProviderImpl> owner_;
    HWND window_ = nullptr;
};

class ElementProvider final : public IRawElementProviderSimple,
                              public IRawElementProviderFragment,
                              public IInvokeProvider,
                              public IToggleProvider,
                              public IRangeValueProvider,
                              public ISelectionItemProvider,
                              public IScrollProvider,
                              public IValueProvider {
public:
    ElementProvider(std::shared_ptr<ProviderImpl> owner, std::wstring key);

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** result) override;
    ULONG STDMETHODCALLTYPE AddRef() override;
    ULONG STDMETHODCALLTYPE Release() override;

    HRESULT STDMETHODCALLTYPE get_ProviderOptions(ProviderOptions* options) override;
    HRESULT STDMETHODCALLTYPE GetPatternProvider(PATTERNID pattern, IUnknown** result) override;
    HRESULT STDMETHODCALLTYPE GetPropertyValue(PROPERTYID property, VARIANT* result) override;
    HRESULT STDMETHODCALLTYPE get_HostRawElementProvider(
        IRawElementProviderSimple** result) override;

    HRESULT STDMETHODCALLTYPE get_FragmentRoot(
        IRawElementProviderFragmentRoot** result) override;
    HRESULT STDMETHODCALLTYPE GetEmbeddedFragmentRoots(SAFEARRAY** result) override;
    HRESULT STDMETHODCALLTYPE SetFocus() override;
    HRESULT STDMETHODCALLTYPE get_BoundingRectangle(UiaRect* result) override;
    HRESULT STDMETHODCALLTYPE GetRuntimeId(SAFEARRAY** result) override;
    HRESULT STDMETHODCALLTYPE Navigate(NavigateDirection direction,
                                       IRawElementProviderFragment** result) override;

    HRESULT STDMETHODCALLTYPE Invoke() override;

    HRESULT STDMETHODCALLTYPE Toggle() override;
    HRESULT STDMETHODCALLTYPE get_ToggleState(ToggleState* state) override;

    HRESULT STDMETHODCALLTYPE SetValue(double value) override;
    HRESULT STDMETHODCALLTYPE SetValue(PCWSTR value) override;
    HRESULT STDMETHODCALLTYPE get_Value(double* value) override;
    HRESULT STDMETHODCALLTYPE get_Value(BSTR* value) override;
    HRESULT STDMETHODCALLTYPE get_Maximum(double* value) override;
    HRESULT STDMETHODCALLTYPE get_Minimum(double* value) override;
    HRESULT STDMETHODCALLTYPE get_LargeChange(double* value) override;
    HRESULT STDMETHODCALLTYPE get_SmallChange(double* value) override;
    HRESULT STDMETHODCALLTYPE get_IsReadOnly(BOOL* read_only) override;

    HRESULT STDMETHODCALLTYPE Select() override;
    HRESULT STDMETHODCALLTYPE AddToSelection() override;
    HRESULT STDMETHODCALLTYPE RemoveFromSelection() override;
    HRESULT STDMETHODCALLTYPE get_IsSelected(BOOL* selected) override;
    HRESULT STDMETHODCALLTYPE get_SelectionContainer(
        IRawElementProviderSimple** container) override;

    HRESULT STDMETHODCALLTYPE Scroll(ScrollAmount horizontalAmount,
                                     ScrollAmount verticalAmount) override;
    HRESULT STDMETHODCALLTYPE SetScrollPercent(double horizontalPercent,
                                               double verticalPercent) override;
    HRESULT STDMETHODCALLTYPE get_HorizontalScrollPercent(double* value) override;
    HRESULT STDMETHODCALLTYPE get_VerticalScrollPercent(double* value) override;
    HRESULT STDMETHODCALLTYPE get_HorizontalViewSize(double* value) override;
    HRESULT STDMETHODCALLTYPE get_VerticalViewSize(double* value) override;
    HRESULT STDMETHODCALLTYPE get_HorizontallyScrollable(BOOL* value) override;
    HRESULT STDMETHODCALLTYPE get_VerticallyScrollable(BOOL* value) override;

private:
    [[nodiscard]] std::optional<UiaElement> Find() const;
    [[nodiscard]] bool Available() const;

    std::atomic<ULONG> references_{ 1 };
    std::shared_ptr<ProviderImpl> owner_;
    std::wstring key_;
};

struct ProviderImpl : std::enable_shared_from_this<ProviderImpl> {
    [[nodiscard]] std::vector<UiaElement> Current() const {
        if (!attached || !snapshot) {
            return {};
        }
        return snapshot();
    }

    [[nodiscard]] std::optional<UiaElement> Find(std::wstring_view key) const {
        for (UiaElement& element : Current()) {
            if (element.key == key) {
                return element;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] int IndexOf(std::wstring_view key) const {
        const std::vector<UiaElement> elements = Current();
        for (std::size_t index = 0; index < elements.size(); ++index) {
            if (elements[index].key == key) {
                return static_cast<int>(index);
            }
        }
        return -1;
    }

    [[nodiscard]] int RuntimeId(const std::wstring& key) {
        const auto existing = runtime_ids.find(key);
        if (existing != runtime_ids.end()) {
            return existing->second;
        }
        const int id = next_runtime_id++;
        runtime_ids.emplace(key, id);
        return id;
    }

    void ReleaseRoot() {
        if (root != nullptr) {
            root->Release();
            root = nullptr;
        }
    }

    void Detach() {
        attached = false;
        snapshot = nullptr;
        invoke = nullptr;
        set_value = nullptr;
        set_toggle = nullptr;
        focus = nullptr;
        set_text = nullptr;
        ReleaseRoot();
    }

    HWND window = nullptr;
    UiaProvider::Snapshot snapshot;
    UiaProvider::Invoke invoke;
    UiaProvider::SetValue set_value;
    UiaProvider::SetToggle set_toggle;
    UiaProvider::Focus focus;
    UiaProvider::SetText set_text;
    bool attached = false;
    RootProvider* root = nullptr;
    std::unordered_map<std::wstring, int> runtime_ids;
    int next_runtime_id = 2;
};

// --- Root provider ---------------------------------------------------------

RootProvider::RootProvider(std::shared_ptr<ProviderImpl> owner, HWND window)
    : owner_(std::move(owner)), window_(window) {}

HRESULT RootProvider::QueryInterface(REFIID riid, void** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple) {
        *result = static_cast<IUnknown*>(static_cast<IRawElementProviderSimple*>(this));
    } else if (riid == IID_IRawElementProviderFragment) {
        *result = static_cast<IRawElementProviderFragment*>(this);
    } else if (riid == IID_IRawElementProviderFragmentRoot) {
        *result = static_cast<IRawElementProviderFragmentRoot*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

ULONG RootProvider::AddRef() {
    return ++references_;
}

ULONG RootProvider::Release() {
    const ULONG remaining = --references_;
    if (remaining == 0) {
        delete this;
    }
    return remaining;
}

HRESULT RootProvider::get_ProviderOptions(ProviderOptions* options) {
    if (options == nullptr) {
        return E_INVALIDARG;
    }
    *options = ProviderOptions_ServerSideProvider;
    return S_OK;
}

HRESULT RootProvider::GetPatternProvider(PATTERNID, IUnknown** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    return S_OK;
}

HRESULT RootProvider::GetPropertyValue(PROPERTYID property, VARIANT* result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    VariantInit(result);
    if (!owner_ || !owner_->attached) {
        return S_OK;
    }
    switch (property) {
    case UIA_NamePropertyId: {
        wchar_t title[256] = {};
        GetWindowTextW(window_, title, static_cast<int>(std::size(title)));
        *result = StringVariant(title[0] != L'\0' ? title : L"Unforgettable Search");
        break;
    }
    case UIA_AutomationIdPropertyId:
        *result = StringVariant(L"UnforgettableSearch");
        break;
    case UIA_ClassNamePropertyId:
        *result = StringVariant(L"UnforgettableSearchWindow");
        break;
    case UIA_FrameworkIdPropertyId:
        *result = StringVariant(L"Win32");
        break;
    case UIA_ControlTypePropertyId:
        *result = IntVariant(UIA_WindowControlTypeId);
        break;
    case UIA_BoundingRectanglePropertyId:
        *result = RectVariant(Bounds());
        break;
    case UIA_IsEnabledPropertyId:
        *result = BoolVariant(true);
        break;
    case UIA_IsKeyboardFocusablePropertyId:
        *result = BoolVariant(true);
        break;
    case UIA_HasKeyboardFocusPropertyId:
        *result = BoolVariant(GetForegroundWindow() == window_);
        break;
    case UIA_IsControlElementPropertyId:
    case UIA_IsContentElementPropertyId:
        *result = BoolVariant(true);
        break;
    case UIA_IsOffscreenPropertyId:
        *result = BoolVariant(false);
        break;
    }
    return S_OK;
}

HRESULT RootProvider::get_HostRawElementProvider(IRawElementProviderSimple** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    return UiaHostProviderFromHwnd(window_, result);
}

HRESULT RootProvider::get_FragmentRoot(IRawElementProviderFragmentRoot** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = static_cast<IRawElementProviderFragmentRoot*>(this);
    AddRef();
    return S_OK;
}

HRESULT RootProvider::GetEmbeddedFragmentRoots(SAFEARRAY** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    return S_OK;
}

HRESULT RootProvider::SetFocus() {
    if (!owner_ || !owner_->attached) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    ::SetFocus(window_);
    return S_OK;
}

RECT RootProvider::Bounds() const {
    RECT client{};
    GetClientRect(window_, &client);
    POINT origin{ 0, 0 };
    ClientToScreen(window_, &origin);
    OffsetRect(&client, origin.x, origin.y);
    return client;
}

HRESULT RootProvider::get_BoundingRectangle(UiaRect* result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = ToUiaRect(Bounds());
    return S_OK;
}

HRESULT RootProvider::GetRuntimeId(SAFEARRAY** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    const int values[2] = { UiaAppendRuntimeId, 1 };
    *result = CreateIntArray(values, 2);
    return *result != nullptr ? S_OK : E_OUTOFMEMORY;
}

HRESULT RootProvider::Navigate(NavigateDirection direction,
                               IRawElementProviderFragment** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (!owner_ || !owner_->attached) {
        return S_OK;
    }
    const std::vector<UiaElement> elements = owner_->Current();
    if (elements.empty()) {
        return S_OK;
    }
    if (direction == NavigateDirection_FirstChild) {
        *result = new ElementProvider(owner_, elements.front().key);
    } else if (direction == NavigateDirection_LastChild) {
        *result = new ElementProvider(owner_, elements.back().key);
    }
    return S_OK;
}

HRESULT RootProvider::ElementProviderFromPoint(double x, double y,
                                               IRawElementProviderFragment** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (!owner_ || !owner_->attached) {
        return S_OK;
    }
    const std::vector<UiaElement> elements = owner_->Current();
    for (auto it = elements.rbegin(); it != elements.rend(); ++it) {
        if (it->offscreen) {
            continue;
        }
        if (x >= it->bounds.left && x < it->bounds.right && y >= it->bounds.top &&
            y < it->bounds.bottom) {
            *result = new ElementProvider(owner_, it->key);
            return S_OK;
        }
    }
    return QueryInterface(IID_IRawElementProviderFragment, reinterpret_cast<void**>(result));
}

HRESULT RootProvider::GetFocus(IRawElementProviderFragment** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (!owner_ || !owner_->attached) {
        return S_OK;
    }
    for (const UiaElement& element : owner_->Current()) {
        if (element.has_focus) {
            *result = new ElementProvider(owner_, element.key);
            return S_OK;
        }
    }
    return QueryInterface(IID_IRawElementProviderFragment, reinterpret_cast<void**>(result));
}

// --- Element provider ------------------------------------------------------

ElementProvider::ElementProvider(std::shared_ptr<ProviderImpl> owner, std::wstring key)
    : owner_(std::move(owner)), key_(std::move(key)) {}

HRESULT ElementProvider::QueryInterface(REFIID riid, void** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (riid == IID_IUnknown || riid == IID_IRawElementProviderSimple) {
        *result = static_cast<IUnknown*>(static_cast<IRawElementProviderSimple*>(this));
    } else if (riid == IID_IRawElementProviderFragment) {
        *result = static_cast<IRawElementProviderFragment*>(this);
    } else if (riid == IID_IInvokeProvider) {
        *result = static_cast<IInvokeProvider*>(this);
    } else if (riid == IID_IToggleProvider) {
        *result = static_cast<IToggleProvider*>(this);
    } else if (riid == IID_IRangeValueProvider) {
        *result = static_cast<IRangeValueProvider*>(this);
    } else if (riid == IID_ISelectionItemProvider) {
        *result = static_cast<ISelectionItemProvider*>(this);
    } else if (riid == IID_IScrollProvider) {
        *result = static_cast<IScrollProvider*>(this);
    } else if (riid == IID_IValueProvider) {
        *result = static_cast<IValueProvider*>(this);
    } else {
        return E_NOINTERFACE;
    }
    AddRef();
    return S_OK;
}

ULONG ElementProvider::AddRef() {
    return ++references_;
}

ULONG ElementProvider::Release() {
    const ULONG remaining = --references_;
    if (remaining == 0) {
        delete this;
    }
    return remaining;
}

bool ElementProvider::Available() const {
    return owner_ && owner_->attached;
}

std::optional<UiaElement> ElementProvider::Find() const {
    if (!Available()) {
        return std::nullopt;
    }
    return owner_->Find(key_);
}

HRESULT ElementProvider::get_ProviderOptions(ProviderOptions* options) {
    if (options == nullptr) {
        return E_INVALIDARG;
    }
    *options = ProviderOptions_ServerSideProvider;
    return S_OK;
}

HRESULT ElementProvider::GetPatternProvider(PATTERNID pattern, IUnknown** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return S_OK;
    }
    switch (element->role) {
    case UiaRole::Button:
    case UiaRole::TabItem:
    case UiaRole::ListItem:
    case UiaRole::MenuItem:
        if (pattern == UIA_InvokePatternId) {
            *result = static_cast<IInvokeProvider*>(this);
        }
        break;
    case UiaRole::Toggle:
        if (pattern == UIA_TogglePatternId) {
            *result = static_cast<IToggleProvider*>(this);
        }
        break;
    case UiaRole::Slider:
        if (pattern == UIA_RangeValuePatternId) {
            *result = static_cast<IRangeValueProvider*>(this);
        }
        break;
    case UiaRole::Scroll:
        if (pattern == UIA_ScrollPatternId) {
            *result = static_cast<IScrollProvider*>(this);
        }
        break;
    case UiaRole::Edit:
        if (pattern == UIA_ValuePatternId) {
            *result = static_cast<IValueProvider*>(this);
        }
        break;
    case UiaRole::Pane:
    case UiaRole::Text:
        break;
    }
    if (element->role == UiaRole::TabItem || element->role == UiaRole::ListItem) {
        if (pattern == UIA_SelectionItemPatternId) {
            *result = static_cast<ISelectionItemProvider*>(this);
        }
    }
    if (*result != nullptr) {
        AddRef();
    }
    return S_OK;
}

HRESULT ElementProvider::GetPropertyValue(PROPERTYID property, VARIANT* result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    VariantInit(result);
    const std::optional<UiaElement> element = Find();
    if (!element) {
        if (property == UIA_IsOffscreenPropertyId) {
            *result = BoolVariant(true);
        } else if (property == UIA_IsEnabledPropertyId) {
            *result = BoolVariant(false);
        }
        return S_OK;
    }
    switch (property) {
    case UIA_NamePropertyId:
        *result = StringVariant(element->name);
        break;
    case UIA_AutomationIdPropertyId:
        *result = StringVariant(element->automation_id.empty() ? element->key
                                                               : element->automation_id);
        break;
    case UIA_HelpTextPropertyId:
        *result = StringVariant(element->help);
        break;
    case UIA_ControlTypePropertyId:
        *result = IntVariant(ControlTypeFor(element->role));
        break;
    case UIA_BoundingRectanglePropertyId:
        *result = RectVariant(element->bounds);
        break;
    case UIA_IsEnabledPropertyId:
        *result = BoolVariant(element->enabled);
        break;
    case UIA_IsKeyboardFocusablePropertyId:
        *result = BoolVariant(element->focusable);
        break;
    case UIA_HasKeyboardFocusPropertyId:
        *result = BoolVariant(element->has_focus);
        break;
    case UIA_IsControlElementPropertyId:
    case UIA_IsContentElementPropertyId:
        *result = BoolVariant(true);
        break;
    case UIA_IsOffscreenPropertyId:
        *result = BoolVariant(element->offscreen);
        break;
    case UIA_ClassNamePropertyId:
        *result = StringVariant(L"UnforgettableSearchControl");
        break;
    case UIA_FrameworkIdPropertyId:
        *result = StringVariant(L"Win32");
        break;
    case UIA_ToggleToggleStatePropertyId:
        if (element->role == UiaRole::Toggle) {
            *result = IntVariant(element->toggled ? ToggleState_On : ToggleState_Off);
        }
        break;
    case UIA_SelectionItemIsSelectedPropertyId:
        if (element->role == UiaRole::TabItem || element->role == UiaRole::ListItem) {
            *result = BoolVariant(element->selected);
        }
        break;
    case UIA_PositionInSetPropertyId:
        if (element->position > 0) {
            *result = IntVariant(element->position);
        }
        break;
    case UIA_SizeOfSetPropertyId:
        if (element->size > 0) {
            *result = IntVariant(element->size);
        }
        break;
    case UIA_ValueValuePropertyId:
        if (element->role == UiaRole::Slider) {
            *result = DoubleVariant(element->value);
        } else if (element->role == UiaRole::Edit) {
            *result = StringVariant(element->text);
        }
        break;
    case UIA_RangeValueValuePropertyId:
        if (element->role == UiaRole::Slider) {
            *result = DoubleVariant(element->value);
        }
        break;
    case UIA_RangeValueMinimumPropertyId:
        if (element->role == UiaRole::Slider) {
            *result = DoubleVariant(element->minimum);
        }
        break;
    case UIA_RangeValueMaximumPropertyId:
        if (element->role == UiaRole::Slider) {
            *result = DoubleVariant(element->maximum);
        }
        break;
    case UIA_RangeValueSmallChangePropertyId:
        if (element->role == UiaRole::Slider) {
            *result = DoubleVariant(element->step);
        }
        break;
    case UIA_RangeValueLargeChangePropertyId:
        if (element->role == UiaRole::Slider) {
            *result = DoubleVariant(element->large_step);
        }
        break;
    case UIA_RangeValueIsReadOnlyPropertyId:
        if (element->role == UiaRole::Slider) {
            *result = BoolVariant(!element->enabled);
        }
        break;
    case UIA_OrientationPropertyId:
        if (element->role == UiaRole::Slider) {
            *result = IntVariant(OrientationType_Horizontal);
        }
        break;
    case UIA_LiveSettingPropertyId:
        if (element->key == L"status" || element->key == L"announce") {
            *result = IntVariant(1);
        }
        break;
    case UIA_IsInvokePatternAvailablePropertyId:
        *result = BoolVariant(element->role == UiaRole::Button ||
                              element->role == UiaRole::TabItem ||
                              element->role == UiaRole::ListItem ||
                              element->role == UiaRole::MenuItem);
        break;
    case UIA_IsTogglePatternAvailablePropertyId:
        *result = BoolVariant(element->role == UiaRole::Toggle);
        break;
    case UIA_IsRangeValuePatternAvailablePropertyId:
        *result = BoolVariant(element->role == UiaRole::Slider);
        break;
    case UIA_IsValuePatternAvailablePropertyId:
        *result = BoolVariant(element->role == UiaRole::Edit);
        break;
    case UIA_ValueIsReadOnlyPropertyId:
        if (element->role == UiaRole::Edit) {
            *result = BoolVariant(element->text_read_only);
        }
        break;
    case UIA_IsSelectionItemPatternAvailablePropertyId:
        *result = BoolVariant(element->role == UiaRole::TabItem ||
                              element->role == UiaRole::ListItem);
        break;
    }
    return S_OK;
}

HRESULT ElementProvider::get_HostRawElementProvider(IRawElementProviderSimple** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    return S_OK;
}

HRESULT ElementProvider::get_FragmentRoot(IRawElementProviderFragmentRoot** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (!Available() || owner_->root == nullptr) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    return owner_->root->QueryInterface(IID_IRawElementProviderFragmentRoot,
                                        reinterpret_cast<void**>(result));
}

HRESULT ElementProvider::GetEmbeddedFragmentRoots(SAFEARRAY** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    return S_OK;
}

HRESULT ElementProvider::SetFocus() {
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (owner_->focus) {
        owner_->focus(key_);
    }
    ::SetFocus(owner_->window);
    return S_OK;
}

HRESULT ElementProvider::get_BoundingRectangle(UiaRect* result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    *result = element ? ToUiaRect(element->bounds) : UiaRect{ 0.0, 0.0, 0.0, 0.0 };
    return S_OK;
}

HRESULT ElementProvider::GetRuntimeId(SAFEARRAY** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const int values[2] = { UiaAppendRuntimeId, owner_->RuntimeId(key_) };
    *result = CreateIntArray(values, 2);
    return *result != nullptr ? S_OK : E_OUTOFMEMORY;
}

HRESULT ElementProvider::Navigate(NavigateDirection direction,
                                  IRawElementProviderFragment** result) {
    if (result == nullptr) {
        return E_INVALIDARG;
    }
    *result = nullptr;
    if (!Available()) {
        return S_OK;
    }
    if (direction == NavigateDirection_Parent) {
        if (owner_->root != nullptr) {
            return owner_->root->QueryInterface(IID_IRawElementProviderFragment,
                                                reinterpret_cast<void**>(result));
        }
        return S_OK;
    }
    if (direction != NavigateDirection_NextSibling &&
        direction != NavigateDirection_PreviousSibling) {
        return S_OK;
    }
    const int index = owner_->IndexOf(key_);
    if (index < 0) {
        return S_OK;
    }
    const std::vector<UiaElement> elements = owner_->Current();
    const int target = direction == NavigateDirection_NextSibling ? index + 1 : index - 1;
    if (target >= 0 && target < static_cast<int>(elements.size())) {
        *result = new ElementProvider(owner_, elements[static_cast<std::size_t>(target)].key);
    }
    return S_OK;
}

HRESULT ElementProvider::Invoke() {
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const std::optional<UiaElement> element = Find();
    if (!element || !element->enabled) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (owner_->invoke) {
        owner_->invoke(key_);
    }
    return S_OK;
}

HRESULT ElementProvider::Toggle() {
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const std::optional<UiaElement> element = Find();
    if (!element || !element->enabled) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (owner_->set_toggle) {
        owner_->set_toggle(key_, !element->toggled);
    }
    return S_OK;
}

HRESULT ElementProvider::get_ToggleState(ToggleState* state) {
    if (state == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *state = element->toggled ? ToggleState_On : ToggleState_Off;
    return S_OK;
}

HRESULT ElementProvider::SetValue(double value) {
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const std::optional<UiaElement> element = Find();
    if (!element || !element->enabled) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const double clamped = std::clamp(value, element->minimum, element->maximum);
    if (owner_->set_value) {
        owner_->set_value(key_, clamped);
    }
    return S_OK;
}

HRESULT ElementProvider::get_Value(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->value;
    return S_OK;
}

HRESULT ElementProvider::SetValue(PCWSTR value) {
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    const std::optional<UiaElement> element = Find();
    if (!element || !element->enabled || element->role != UiaRole::Edit ||
        element->text_read_only) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (owner_->set_text) {
        owner_->set_text(key_, value != nullptr ? value : L"");
    }
    return S_OK;
}

HRESULT ElementProvider::get_Value(BSTR* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    *value = nullptr;
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = SysAllocString(element->text.c_str());
    return *value != nullptr ? S_OK : E_OUTOFMEMORY;
}

HRESULT ElementProvider::get_Maximum(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->maximum;
    return S_OK;
}

HRESULT ElementProvider::get_Minimum(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->minimum;
    return S_OK;
}

HRESULT ElementProvider::get_LargeChange(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->large_step;
    return S_OK;
}

HRESULT ElementProvider::get_SmallChange(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->step;
    return S_OK;
}

HRESULT ElementProvider::get_IsReadOnly(BOOL* read_only) {
    if (read_only == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *read_only = element->role == UiaRole::Edit
                     ? (element->text_read_only ? TRUE : FALSE)
                     : (element->enabled ? FALSE : TRUE);
    return S_OK;
}

HRESULT ElementProvider::Select() {
    if (!Available()) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (owner_->focus) {
        owner_->focus(key_);
    } else if (owner_->invoke) {
        owner_->invoke(key_);
    }
    return S_OK;
}

HRESULT ElementProvider::AddToSelection() {
    return UIA_E_NOTSUPPORTED;
}

HRESULT ElementProvider::RemoveFromSelection() {
    return UIA_E_NOTSUPPORTED;
}

HRESULT ElementProvider::get_IsSelected(BOOL* selected) {
    if (selected == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *selected = element->selected ? TRUE : FALSE;
    return S_OK;
}

HRESULT ElementProvider::get_SelectionContainer(IRawElementProviderSimple** container) {
    if (container == nullptr) {
        return E_INVALIDARG;
    }
    *container = nullptr;
    if (!Available() || owner_->root == nullptr) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    return owner_->root->QueryInterface(IID_IRawElementProviderSimple,
                                        reinterpret_cast<void**>(container));
}

// --- Scroll pattern --------------------------------------------------------

HRESULT ElementProvider::get_HorizontalScrollPercent(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    *value = UIA_ScrollPatternNoScroll;
    return S_OK;
}

HRESULT ElementProvider::get_VerticalScrollPercent(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->scrollable ? element->scroll_percent : UIA_ScrollPatternNoScroll;
    return S_OK;
}

HRESULT ElementProvider::get_HorizontalViewSize(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    *value = 100.0;
    return S_OK;
}

HRESULT ElementProvider::get_VerticalViewSize(double* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->view_size;
    return S_OK;
}

HRESULT ElementProvider::get_HorizontallyScrollable(BOOL* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    *value = FALSE;
    return S_OK;
}

HRESULT ElementProvider::get_VerticallyScrollable(BOOL* value) {
    if (value == nullptr) {
        return E_INVALIDARG;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    *value = element->scrollable ? TRUE : FALSE;
    return S_OK;
}

HRESULT ElementProvider::Scroll(ScrollAmount horizontalAmount,
                                ScrollAmount verticalAmount) {
    if (horizontalAmount != ScrollAmount_NoAmount) {
        return UIA_E_NOTSUPPORTED;
    }
    if (verticalAmount == ScrollAmount_NoAmount) {
        return S_OK;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (!element->scrollable || !owner_->set_value) {
        return S_OK;
    }
    double delta = 0.0;
    switch (verticalAmount) {
    case ScrollAmount_SmallDecrement:
        delta = -element->step;
        break;
    case ScrollAmount_LargeDecrement:
        delta = -element->large_step;
        break;
    case ScrollAmount_SmallIncrement:
        delta = element->step;
        break;
    case ScrollAmount_LargeIncrement:
        delta = element->large_step;
        break;
    default:
        return S_OK;
    }
    const double target = std::clamp(element->scroll_percent + delta, 0.0, 100.0);
    owner_->set_value(key_, target);
    return S_OK;
}

HRESULT ElementProvider::SetScrollPercent(double horizontalPercent,
                                          double verticalPercent) {
    if (horizontalPercent != UIA_ScrollPatternNoScroll) {
        return UIA_E_NOTSUPPORTED;
    }
    if (verticalPercent == UIA_ScrollPatternNoScroll) {
        return S_OK;
    }
    const std::optional<UiaElement> element = Find();
    if (!element) {
        return UIA_E_ELEMENTNOTAVAILABLE;
    }
    if (!element->scrollable || !owner_->set_value) {
        return S_OK;
    }
    owner_->set_value(key_, std::clamp(verticalPercent, 0.0, 100.0));
    return S_OK;
}

} // namespace

struct UiaProvider::Impl final : ProviderImpl {};

// --- Public provider -------------------------------------------------------

UiaProvider::UiaProvider() = default;

UiaProvider::~UiaProvider() {
    Detach();
}

bool UiaProvider::Initialize(HWND window, Snapshot snapshot, Invoke invoke, SetValue set_value,
                             SetToggle set_toggle, Focus focus, SetText set_text) {
    if (window == nullptr) {
        return false;
    }
    Detach();
    auto impl = std::make_shared<UiaProvider::Impl>();
    impl->window = window;
    impl->snapshot = std::move(snapshot);
    impl->invoke = std::move(invoke);
    impl->set_value = std::move(set_value);
    impl->set_toggle = std::move(set_toggle);
    impl->focus = std::move(focus);
    impl->set_text = std::move(set_text);
    impl->attached = true;
    impl->root = new RootProvider(impl, window);
    impl_ = std::move(impl);
    return true;
}

void UiaProvider::Detach() {
    if (impl_) {
        impl_->Detach();
        impl_.reset();
    }
}

LRESULT UiaProvider::HandleGetObject(WPARAM wparam, LPARAM lparam) {
    if (!impl_ || !impl_->attached || impl_->root == nullptr) {
        return 0;
    }
    if (static_cast<LONG>(lparam) == UiaRootObjectId) {
        return UiaReturnRawElementProvider(impl_->window, wparam, lparam, impl_->root);
    }
    return 0;
}

void UiaProvider::NotifyLiveRegion(std::wstring_view key) {
    if (!impl_ || !impl_->attached || impl_->root == nullptr) {
        return;
    }
    for (const UiaElement& element : impl_->Current()) {
        if (element.key != key) {
            continue;
        }
        auto* provider = new ElementProvider(impl_, element.key);
        UiaRaiseAutomationEvent(provider, UIA_LiveRegionChangedEventId);
        provider->Release();
        return;
    }
}

void UiaProvider::NotifyStructureChanged() {
    if (!impl_ || !impl_->attached || impl_->root == nullptr) {
        return;
    }
    UiaRaiseStructureChangedEvent(impl_->root, StructureChangeType_ChildrenInvalidated, nullptr, 0);
}

void UiaProvider::NotifySelected(std::wstring_view key) {
    if (!impl_ || !impl_->attached || impl_->root == nullptr) {
        return;
    }
    for (const UiaElement& element : impl_->Current()) {
        if (element.key != key) {
            continue;
        }
        auto* provider = new ElementProvider(impl_, element.key);
        UiaRaiseAutomationEvent(provider, UIA_SelectionItem_ElementSelectedEventId);
        provider->Release();
        return;
    }
}

} // namespace uf::ui
