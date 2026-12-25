// A real phone, over this Mac's own Bluetooth: the Mac acts as the car's hands-free unit and the page passes everything on to the
// unit. A program of its own beside the main one; commands on its input, one line of JSON per event on its output. It writes no file.
// Commands: list | connect <address> | disconnect | dial <number> | answer | end | tone <0-9*#>
#import <Foundation/Foundation.h>
#import <IOBluetooth/IOBluetooth.h>
static void tell(NSDictionary *d) { NSData *j = [NSJSONSerialization dataWithJSONObject:d options:0 error:nil]; if (j) { fwrite(j.bytes, 1, j.length, stdout); fputc('\n', stdout); fflush(stdout); } }
@interface Link : NSObject <IOBluetoothHandsFreeDeviceDelegate> { IOBluetoothHandsFreeDevice *hf; } @end
@implementation Link
- (void)list { NSMutableArray *a = [NSMutableArray array]; for (IOBluetoothDevice *d in [IOBluetoothDevice pairedDevices]) if (d.deviceClassMajor == kBluetoothDeviceClassMajorPhone || d.handsFreeAudioGateway) [a addObject:@{ @"name": d.name ?: @"Phone", @"address": d.addressString ?: @"" }]; tell(@{ @"phones": a }); }
- (void)drop { if (hf) { hf.delegate = nil; [hf disconnect]; hf = nil; } }
- (void)line:(NSString *)l { NSRange r = [l rangeOfString:@" "]; NSString *w = r.length ? [l substringToIndex:r.location] : l, *x = r.length ? [l substringFromIndex:r.location + 1] : @"";
  if ([w isEqual:@"list"]) [self list];
  else if ([w isEqual:@"connect"]) { [self drop]; IOBluetoothDevice *d = [IOBluetoothDevice deviceWithAddressString:x]; if (!d) { tell(@{ @"error": @"This phone is not known to the Mac any more." }); return; }
    if (!d.handsFreeAudioGateway) [d performSDPQuery:nil]; hf = [[IOBluetoothHandsFreeDevice alloc] initWithDevice:d delegate:self]; if (!hf) { tell(@{ @"error": @"macOS offers no hands-free link to this phone." }); return; }
    hf.supportedFeatures = IOBluetoothHandsFreeDeviceFeatureCLIPresentation | IOBluetoothHandsFreeDeviceFeatureEnhancedCallStatus | IOBluetoothHandsFreeDeviceFeatureRemoteVolumeControl; [hf connect]; }
  else if ([w isEqual:@"disconnect"]) { [self drop]; tell(@{ @"connected": @NO }); }
  else if (!hf || !hf.isConnected) tell(@{ @"error": @"No phone is connected." });
  else if ([w isEqual:@"dial"]) [hf dialNumber:x]; else if ([w isEqual:@"answer"]) [hf acceptCall]; else if ([w isEqual:@"end"]) [hf endCall]; else if ([w isEqual:@"tone"]) [hf sendDTMF:x]; }
- (void)handsFree:(IOBluetoothHandsFree *)d connected:(NSNumber *)s { if (s.intValue) tell(@{ @"error": [NSString stringWithFormat:@"The phone did not accept the link (%d).", s.intValue] }); else { tell(@{ @"connected": @YES, @"name": d.device.name ?: @"Phone" }); [hf currentCallList]; } }
- (void)handsFree:(IOBluetoothHandsFree *)d disconnected:(NSNumber *)s { tell(@{ @"connected": @NO }); }
- (void)handsFree:(IOBluetoothHandsFree *)d scoConnectionOpened:(NSNumber *)s { tell(@{ @"audio": @YES }); }
- (void)handsFree:(IOBluetoothHandsFree *)d scoConnectionClosed:(NSNumber *)s { tell(@{ @"audio": @NO }); }
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d isServiceAvailable:(NSNumber *)n { tell(@{ @"service": n }); }
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d isCallActive:(NSNumber *)n { tell(@{ @"active": n }); if (n.boolValue) [d transferAudioToComputer]; }
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d callSetupMode:(NSNumber *)n { tell(@{ @"setup": n }); if (n.intValue > 1) [d currentCallList]; } // 0 none, 1 it rings, 2 dialling, 3 the other side rings
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d signalStrength:(NSNumber *)n { tell(@{ @"signal": n }); }
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d batteryCharge:(NSNumber *)n { tell(@{ @"battery": n }); }
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d currentCall:(NSDictionary *)c { id n = c[IOBluetoothHandsFreeCallNumber]; if ([n isKindOfClass:NSString.class]) tell(@{ @"from": n }); }
- (void)handsFree:(IOBluetoothHandsFreeDevice *)d incomingCallFrom:(NSString *)n { tell(@{ @"from": n ?: @"" }); }
@end
int main(void) { @autoreleasepool { Link *l = [Link new]; NSFileHandle *in = [NSFileHandle fileHandleWithStandardInput]; __block NSMutableData *b = [NSMutableData data];
  in.readabilityHandler = ^(NSFileHandle *h) { NSData *x = h.availableData; if (!x.length) { h.readabilityHandler = nil; dispatch_async(dispatch_get_main_queue(), ^{ [l drop]; exit(0); }); return; }
    dispatch_async(dispatch_get_main_queue(), ^{ [b appendData:x]; for (;;) { const char *p = b.bytes, *q = b.length ? memchr(p, '\n', b.length) : 0; if (!q) break; NSString *s = [[NSString alloc] initWithBytes:p length:q - p encoding:NSUTF8StringEncoding]; [b replaceBytesInRange:NSMakeRange(0, q - p + 1) withBytes:0 length:0]; if (s.length) [l line:s]; } }); };
  [[NSRunLoop mainRunLoop] run]; } return 0; }
