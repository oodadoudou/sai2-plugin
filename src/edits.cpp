#include "edits.h"
#include "sai.h"

namespace edits {
namespace {
const sai::Edits& at() { return sai::host->edits; }
template <class F> F* call(uintptr_t rva) { return reinterpret_cast<F*>(sai::base + rva); }
template <class T> T& in(void* p, int offset) { return *reinterpret_cast<T*>(static_cast<char*>(p) + offset); }

struct NewLayer { int a = 0, kind = 4; uint8_t b = 0, c = 1, d[2] = {}; RECT area{}; int e = 0; void *f = nullptr, *g = nullptr; };
static_assert(sizeof(NewLayer) == 0x30, "layout of SAI2's new layer request");

// On SAI2's worker thread. The same steps as its "merge visible layers", without deleting the layers that went in.
void stamp(void* task) {
    void* doc = in<void*>(task, 0x60);
    call<void(void*)>(at().settle)(doc);
    call<void(void*, int, bool)>(at().step)(doc, 0x1a, true);
    call<void(void*, const wchar_t*)>(at().step_name)(doc, L"盖印可见图层");
    NewLayer n;
    n.area = in<RECT>(doc, 0x20);
    RECT area = n.area;
    if (void* layer = call<void*(void*, NewLayer*)>(at().add_layer)(doc, &n)) {
        call<void(void*, void*)>(at().make_current)(doc, layer);
        void* change = call<void*(void*, void*, int)>(at().change)(doc, layer, 2);
        call<void(void*, void*, void*, RECT*)>(at().flatten)(doc, layer, change, &area);
        call<void(void*, void*, void*)>(at().changed)(change, doc, layer);
    }
    for (uintptr_t f : at().finish) call<void(void*)>(f)(doc);
}
}  // namespace

bool ready() {
    const sai::Filters& f = sai::host->filters;
    return sai::at<void*>(f.app) && sai::at<void*>(f.doc) && !sai::at<int>(f.busy) && !sai::at<void*>(f.current);
}

bool stamp_visible() {
    if (!ready()) return false;
    call<int(void (*)(void*), void*, void*)>(at().run)(stamp, sai::at<void*>(sai::host->filters.doc), nullptr);
    return true;
}

}  // namespace edits
