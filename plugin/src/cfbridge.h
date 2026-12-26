#ifndef __CF_BRIDGE_H__
#define __CF_BRIDGE_H__

#include <string>
#include <vector>
#include <unordered_map>
#include <CoreFoundation/CoreFoundation.h>


namespace cfbridge {


template<class T> bool is(CFTypeRef v) = delete;
template<> inline bool is<bool>(CFTypeRef v) {
    return v && CFGetTypeID(v) == CFBooleanGetTypeID();
}
template<> inline bool is<std::string>(CFTypeRef v) {
    return v && CFGetTypeID(v) == CFStringGetTypeID();
}
inline bool is_dict(CFTypeRef v) {
    return v && CFGetTypeID(v) == CFDictionaryGetTypeID();
}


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
template<>
inline std::unordered_map<std::string, std::string> as(
    const CFPropertyListRef &v) {
    std::unordered_map<std::string, std::string> r;
    if (!is_dict(v)) return r;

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
    return CFStringCreateWithCString(nullptr, v.c_str(), kCFStringEncodingUTF8);
}
template<>
inline CFPropertyListRef as(
    const std::unordered_map<std::string, std::string> &map) {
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


} // namespace cfbridge


#endif //__CF_BRIDGE_H__
