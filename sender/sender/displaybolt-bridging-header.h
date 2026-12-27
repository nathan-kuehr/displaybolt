// Bridging-Header.h
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>

#include "../../common/product.h"
#include "../../common/protocol.h"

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
