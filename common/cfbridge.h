#ifndef __CF_BRIDGE_H__
#define __CF_BRIDGE_H__

#include <memory>
#include <string>
#include <type_traits>
#include <unordered_map>
#include <vector>

#include <CoreFoundation/CoreFoundation.h>


namespace cfbridge {

// Only implemented string:string dicts
using Dict = std::unordered_map<std::string, std::string>;

// Currently, only strings and property lists are ref types being worked with
template<class T>
constexpr bool isCFReferenceType =
    std::is_same_v<T, CFStringRef> || std::is_same_v<T, CFPropertyListRef>;


/// @brief Checks if @p v is of CF type equivalent to @p T
template<class T> bool is(CFTypeRef v) = delete; // Non-impl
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


/// @brief Owns a CF object, releases it automatically, e.g. Ref<CFStringRef>
/// This takes over CF references and implements auto release
/// e.g. CFStringRef -> Ref<CFStringRef> (internally stored: __CFString)
struct Releaser {
    void operator()(CFTypeRef v) const { CFRelease(v); }
};
template<class T>
using Ref = std::unique_ptr<std::remove_pointer_t<T>, Releaser>;

/// @brief Checks if @p T is a specialization of Ref<>
template<class T> constexpr bool isRef                               = false;
template<class U> constexpr bool isRef<std::unique_ptr<U, Releaser>> = true;

// Added support for auto-release refs
template<class T> bool is(const Ref<CFTypeRef> &v) {
    return is<T>(v.get());
}
// Added support for auto-release refs
template<class T, class U> T as(const std::unique_ptr<U, Releaser> &v) {
    return as<T, U *>(v.get());
}


/// @brief Like as(), but the CF object is released automatically
template<class T, class U> Ref<T> make(const U &v) {
    return Ref<T>(as<T>(v));
}

} // namespace cfbridge


#endif //__CF_BRIDGE_H__
