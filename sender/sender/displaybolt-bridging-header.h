// Bridging-Header.h
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

#include "../../common/product.h"
#include "../../common/protocol.h"
#include "../../plugin/client/plugin-client.h"
#include "../../common/shared-mem.h"

inline static uint32_t dpb_video_magic(void) {
    return DPB_VIDEO_MAGIC;
}
inline static uint32_t dpb_audio_magic(void) {
    return DPB_AUDIO_MAGIC;
}

inline static uint32_t dpb_tile_width(void) {
    return DPB_TILE_WIDTH;
}
inline static uint32_t dpb_tile_height(void) {
    return DPB_TILE_HEIGHT;
}
inline static uint32_t dpb_tile_number(void) {
    return DPB_TILE_NUMBER;
}
inline static uint32_t dpb_tile_bytes(void) {
    return DPB_TILE_BYTES;
}


@class CGVirtualDisplay;

@interface CGVirtualDisplayDescriptor: NSObject
@property(retain, nonatomic) dispatch_queue_t queue;
@property(retain, nonatomic) NSString        *name;
@property(nonatomic) unsigned int             maxPixelsWide;
@property(nonatomic) unsigned int             maxPixelsHigh;
@property(nonatomic) CGSize                   sizeInMillimeters;
@property(nonatomic) unsigned int             serialNum;
@property(nonatomic) unsigned int             productID;
@property(nonatomic) unsigned int             vendorID;
@property(copy, nonatomic) void (^terminationHandler)(id, CGVirtualDisplay *);
@end

@interface CGVirtualDisplayMode: NSObject
- (instancetype)initWithWidth:(NSUInteger)w
                       height:(NSUInteger)h
                  refreshRate:(CGFloat)hz;
@end

@interface CGVirtualDisplaySettings: NSObject
@property(retain, nonatomic) NSArray<CGVirtualDisplayMode *> *modes;
@property(nonatomic) unsigned int                             hiDPI;
@end

@interface                                       CGVirtualDisplay: NSObject
@property(readonly, nonatomic) CGDirectDisplayID displayID;
- (instancetype)initWithDescriptor:(CGVirtualDisplayDescriptor *)d;
- (BOOL)applySettings:(CGVirtualDisplaySettings *)s;
@end
