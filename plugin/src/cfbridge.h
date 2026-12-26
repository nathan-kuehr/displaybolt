#ifndef __CF_BRIDGE_H__
#define __CF_BRIDGE_H__

#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <CoreFoundation/CoreFoundation.h>


namespace cfbridge {

using Dict = std::unordered_map<std::string, std::string>;


/// @brief Owns a CF object, releases it automatically, e.g. Ref<CFStringRef>
struct Releaser {
    void operator()(CFTypeRef v) const { CFRelease(v); }
};
template<class T>
using Ref = std::unique_ptr<std::remove_pointer_t<T>, Releaser>;


template<class T> bool is(CFTypeRef v) = delete;
template<> inline bool is<std::string>(CFTypeRef v) {
    return v && CFGetTypeID(v) == CFStringGetTypeID();
}
template<> inline bool is<Dict>(CFTypeRef v) {
    return v && CFGetTypeID(v) == CFDictionaryGetTypeID();
}


/// @brief Converts C++ <-> CF. The caller has to release a returned CF object
template<class T, class U> T as(const U &v) = delete;
template<> inline bool       as(const CFStringRef &v) {
    return is<std::string>(v) && CFEqual(v, CFSTR("1"));
}
template<> inline std::string as(const CFStringRef &v) {
    std::vector<char> buf(1, '\0');

    if (is<std::string>(v)) {
        // Works only if underlying is UTF8
        const char *p = CFStringGetCStringPtr(v, kCFStringEncodingUTF8);
        if (p) return p;

        CFIndex len_utf16 = CFStringGetLength(v);
        CFIndex len =
            CFStringGetMaximumSizeForEncoding(len_utf16, kCFStringEncodingUTF8);

        buf.resize(len + 1, '\0');
        if (!CFStringGetCString(v, buf.data(), buf.size(),
                                kCFStringEncodingUTF8)) {
            buf[0] = '\0';
        }
    }
    return buf.data();
}
template<> inline Dict as(const CFPropertyListRef &v) {
    Dict r;
    if (!is<Dict>(v)) return r;

    auto    dict = static_cast<CFDictionaryRef>(v);
    CFIndex n    = CFDictionaryGetCount(dict);

    std::vector<const void *> keys(n), vals(n);
    CFDictionaryGetKeysAndValues(dict, keys.data(), vals.data());

    for (CFIndex i = 0; i < n; i++) {
        auto k = static_cast<CFStringRef>(keys[i]);
        auto v = static_cast<CFStringRef>(vals[i]);

        if (is<std::string>(k) && is<std::string>(v)) {
            r.insert({as<std::string>(k), as<std::string>(v)});
        }
    }

    return r;
}

template<> inline CFStringRef as(const bool &v) {
    return CFStringCreateCopy(nullptr, v ? CFSTR("1") : CFSTR("0"));
}
template<> inline CFStringRef as(const std::string &v) {
    auto s =
        CFStringCreateWithCString(nullptr, v.c_str(), kCFStringEncodingUTF8);
    // Invalid UTF-8 -> empty string, because CFRelease(nullptr) crashes
    return s ? s : CFStringCreateCopy(nullptr, CFSTR(""));
}
template<> inline CFPropertyListRef as(const Dict &map) {
    std::vector<CFTypeRef> keys, vals;

    for (const auto &[k, v] : map) {
        keys.push_back(as<CFStringRef>(k));
        vals.push_back(as<CFStringRef>(v));
    }

    auto dict = CFDictionaryCreate(nullptr, keys.data(), vals.data(),
                                   keys.size(), &kCFTypeDictionaryKeyCallBacks,
                                   &kCFTypeDictionaryValueCallBacks);

    // Dictionary retains its entries -> release our references
    for (auto k : keys) CFRelease(k);
    for (auto v : vals) CFRelease(v);

    return dict;
}

/// @brief Like as(), but the CF object is released automatically
template<class T, class U> Ref<T> make(const U &v) {
    return Ref<T>(as<T>(v));
}


} // namespace cfbridge


#endif //__CF_BRIDGE_H__
