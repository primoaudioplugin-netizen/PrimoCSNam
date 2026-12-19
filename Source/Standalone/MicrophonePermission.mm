#import <AVFoundation/AVFoundation.h>

bool primoMicrophoneAccessDenied(){
 if(@available(macOS 10.14,*)){
  const auto status=[AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeAudio];
  return status==AVAuthorizationStatusDenied || status==AVAuthorizationStatusRestricted;
 }
 return false;
}
