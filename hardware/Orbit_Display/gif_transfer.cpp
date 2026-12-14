#include "gif_transfer.h"
#include <FFat.h>
#include <HTTPClient.h>
#include <WiFi.h>
#include <esp_heap_caps.h>
#include <esp_partition.h>
#include <mbedtls/sha256.h>
#include <miniz.h>
#include <algorithm>
#include <memory>

namespace {
constexpr size_t blockBytes=16384, frameBytes=192*192*2, maxRaw=12+72*frameBytes;
constexpr char cacheDir[]="/orbit-gif-v1";
constexpr char owner[]="/orbit-gif-v1/OWNER";
constexpr char stage[]="/orbit-gif-v1/incoming.part";
constexpr char marker[]="Orbit GIF cache 1";
struct FreeMemory { void operator()(void* p) const { heap_caps_free(p); } };
using Buffer=std::unique_ptr<uint8_t,FreeMemory>;
Buffer buffer(size_t n) { return Buffer(static_cast<uint8_t*>(heap_caps_malloc(n,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT))); }
bool fullHash(const char* value) {
  if(strlen(value)!=64) return false;
  for(const char* p=value;*p;++p) if(!isxdigit((unsigned char)*p)) return false;
  return true;
}
bool blankPartition(const esp_partition_t* partition) {
  uint8_t chunk[1024];
  for (size_t off=0;off<partition->size;off+=sizeof(chunk)) {
    const size_t n=std::min(sizeof(chunk),size_t(partition->size)-off);
    if(esp_partition_read(partition,off,chunk,n)!=ESP_OK) return false;
    for(size_t i=0;i<n;++i) if(chunk[i]!=0xff) return false;
    if((off&65535)==0) delay(1);
  }
  return true;
}
bool openCache() {
  static bool checked=false, ready=false;
  if(checked) return ready;
  checked=true;
  const auto* p=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,ESP_PARTITION_SUBTYPE_DATA_FAT,"ffat");
  if(!p || !FFat.begin(blankPartition(p),"/ffat",5,"ffat")) return false;
  if(!FFat.exists(cacheDir)) {
    if(!FFat.mkdir(cacheDir)) return false;
    File file=FFat.open(owner,FILE_WRITE);
    if(!file || file.print(marker)!=strlen(marker)) return false;
  }
  File file=FFat.open(owner,FILE_READ);
  char tag[sizeof(marker)]={};
  if(!file || file.size()!=strlen(marker) || file.read((uint8_t*)tag,strlen(marker))!=strlen(marker) || strcmp(tag,marker)) return false;
  if(FFat.exists(stage)) FFat.remove(stage);
  return ready=true;
}
bool reserveCache(size_t bytes) {
  while(FFat.freeBytes()<bytes+65536) {
    File folder=FFat.open(cacheDir);
    String victim;
    time_t oldest=0;
    for(File f=folder.openNextFile();f;f=folder.openNextFile()) {
      String name=f.name();
      if(f.isDirectory()||!name.endsWith(".ogz")) continue;
      name.remove(name.length()-4);
      if(!fullHash(name.c_str())) continue;
      if(!victim.length()||f.getLastWrite()<oldest) {victim=f.path();oldest=f.getLastWrite();}
    }
    folder.close();
    if(!victim.length()||!FFat.remove(victim)) return false;
  }
  return true;
}
struct Input {
  File disk, copy;
  NetworkClient* net=nullptr;
  size_t remaining=0, total=0;
  int reported=-1;
  void (*progress)(int)=nullptr;
  bool read(uint8_t* dst,size_t n) {
    if(n>remaining) return false;
    const size_t got=net?net->readBytes((char*)dst,n):disk.read(dst,n);
    if(got!=n) return false;
    remaining-=n;
    if(copy && copy.write(dst,n)!=n) copy.close();
    if(net && progress && total) {
      int percent=int(100*(total-remaining)/total);
      if(percent/10!=reported) {reported=percent/10;progress(percent);}
    }
    return true;
  }
};
bool unpack(Input& input,uint8_t* raw,size_t size,bool& compact) {
  uint8_t header[8];
  if(!input.read(header,sizeof(header))) return false;
  compact=!memcmp(header,"OGZ1",4);
  if(!compact) {
    if(memcmp(header,"ORBG",4)||input.total!=size) return false;
    memcpy(raw,header,8);
    for(size_t at=8;at<size;at+=blockBytes)
      if(!input.read(raw+at,std::min(blockBytes,size-at))) return false;
    return true;
  }
  const uint32_t encodedSize=uint32_t(header[4])|(uint32_t(header[5])<<8)|(uint32_t(header[6])<<16)|(uint32_t(header[7])<<24);
  if(encodedSize!=size) return false;
  Buffer scratch=buffer(sizeof(tinfl_decompressor)+blockBytes);
  if(!scratch) return false;
  auto* inflater=reinterpret_cast<tinfl_decompressor*>(scratch.get());
  uint8_t* compressed=scratch.get()+sizeof(tinfl_decompressor);
  for(size_t at=0;at<size;at+=blockBytes) {
    uint8_t desc[3];
    if(!input.read(desc,3)) return false;
    size_t n=desc[1]|(uint16_t(desc[2])<<8), wanted=std::min(blockBytes,size-at);
    if(!n||n>wanted||desc[0]>2) return false;
    if(desc[0]==0) {
      if(n!=wanted||!input.read(raw+at,n)) return false;
    } else {
      if(!input.read(compressed,n)) return false;
      tinfl_init(inflater);
      size_t used=n, produced=wanted;
      if(tinfl_decompress(inflater,compressed,&used,raw+at,raw+at,&produced,
           TINFL_FLAG_PARSE_ZLIB_HEADER|TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF)!=TINFL_STATUS_DONE
           ||used!=n||produced!=wanted) return false;
      if(desc[0]==2) {
        if(at<12+frameBytes) return false;
        for(size_t i=0;i<wanted;++i) raw[at+i]^=raw[at+i-frameBytes];
      }
    }
    if((at&0x3ffff)==0) delay(1);
  }
  return input.remaining==0;
}
bool validClip(const uint8_t* raw,const OrbitControls& clip,OrbitGif& gif) {
  if(memcmp(raw,"ORBG",4)) return false;
  gif.width=raw[4]|(raw[5]<<8);gif.height=raw[6]|(raw[7]<<8);
  gif.frames=raw[8]|(raw[9]<<8);gif.fps=raw[10]|(raw[11]<<8);
  if(gif.width!=192||gif.height!=192||!gif.frames||gif.frames>72||gif.fps!=12||clip.assetBytes!=12+frameBytes*gif.frames) return false;
  uint8_t digest[32];
  if(mbedtls_sha256(raw,clip.assetBytes,digest,0)!=0) return false;
  const char digits[]="0123456789abcdef";
  for(int i=0;i<32;++i) if(digits[digest[i]>>4]!=clip.assetHash[i*2]||digits[digest[i]&15]!=clip.assetHash[i*2+1]) return false;
  return true;
}
}

bool loadOrbitGif(const OrbitControls& clip,const String& address,const String& key,
                  bool networkAllowed,OrbitGif& gif,GifLoad& receipt,void (*progress)(int)) {
  if(clip.assetBytes<12||clip.assetBytes>maxRaw||!fullHash(clip.assetHash)) return false;
  const bool cache=openCache();
  const String path=String(cacheDir)+"/"+clip.assetHash+".ogz";
  const bool local=cache&&FFat.exists(path);
  if(!local&&!networkAllowed) return false;
  const uint32_t start=millis();
  Buffer raw=buffer(clip.assetBytes);
  for(int n=0;!raw&&n<12;++n) {delay(25);raw=buffer(clip.assetBytes);}
  if(!raw) return false;
  bool compact=false;
  if(local) {
    Input in;
    in.disk=FFat.open(path,FILE_READ);
    in.remaining=in.total=in.disk?in.disk.size():0;
    bool ok=in.disk&&unpack(in,raw.get(),clip.assetBytes,compact)&&validClip(raw.get(),clip,gif);
    in.disk.close();
    if(ok) {receipt.fromCache=true; receipt.cached=true;}
    else FFat.remove(path);
  }
  if(!receipt.fromCache) {
    if(!networkAllowed) return false;
    NetworkClient client; HTTPClient http;
    http.setConnectTimeout(1600);http.setTimeout(10000);http.useHTTP10(true);
    if(!http.begin(client,address+"/asset/"+clip.asset)) return false;
    http.addHeader("Authorization","Bearer "+key);
    String mac=WiFi.macAddress();mac.replace(":","");mac.toLowerCase();
    http.addHeader("X-Round-Device","round-"+mac);
    http.addHeader("X-Orbit-GIF","blocks-v1");
    int code=http.GET(), size=http.getSize();
    if(code!=200||size<8||size>int(clip.assetBytes+8+3*((clip.assetBytes+blockBytes-1)/blockBytes))) return false;
    Input in;
    in.net=http.getStreamPtr();in.remaining=in.total=size;in.progress=progress;
    if(cache&&reserveCache(size)) in.copy=FFat.open(stage,FILE_WRITE);
    bool ok=unpack(in,raw.get(),clip.assetBytes,compact)&&validClip(raw.get(),clip,gif);
    if(in.copy) in.copy.flush();
    bool written=in.copy&&in.copy.size()==size;
    in.copy.close();http.end();
    if(cache&&FFat.exists(stage)) {
      if(ok&&written&&compact) receipt.cached=FFat.rename(stage,path);
      if(!receipt.cached) FFat.remove(stage);
    }
    if(!ok) return false;
    receipt.wireBytes=size;
  }
  receipt.elapsedMs=millis()-start;
  gif.data=raw.release();gif.bytes=clip.assetBytes;
  snprintf(gif.id,sizeof(gif.id),"%s",clip.asset);
  return true;
}

bool orbitStorageReady() { return openCache(); }
