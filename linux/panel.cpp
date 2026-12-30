#include "panel.h"
#include <cerrno>
#include <filesystem>
#include <fstream>
#include <linux/hidraw.h>
#include <linux/input.h>
#include <fcntl.h>
#include <sys/ioctl.h>
#include <unistd.h>

// HID short items use a size code in the low two bits (3 means four
// bytes). Check the same application collection and output size as Windows.
bool LinuxPanel::supportsDescriptor(const std::uint8_t* bytes, std::size_t length) noexcept {
    if (!bytes || length>HID_MAX_DESCRIPTOR_SIZE) return false;
    struct Globals {
        unsigned page = 0, id = 0, bits = 0, count = 0;
    } state, stack[16]{};
    unsigned saved = 0, depth = 0, usage = 0, payload = 0;
    constexpr unsigned targetBits = (Report{}.size()-1)*8;
    bool panel = false;
    for (std::size_t pos=0; pos<length;) {
        const unsigned tag=bytes[pos++];
        if (tag==0xfe) return false; // Long items are not used by this device.
        const unsigned size=(tag & 3)==3 ? 4 : tag & 3;
        if (size>length-pos) return false;
        unsigned value=0;
        for (unsigned i=0; i<size; ++i)
            value |= static_cast<unsigned>(bytes[pos++]) << (8*i);
        switch (tag & 0xfc) {
            case 0x04: state.page=value; break;
            case 0x74: state.bits=value; break;
            case 0x84: state.id=value; break;
            case 0x94: state.count=value; break;
            case 0xa4:
                if (saved==16) return false;
                stack[saved++]=state;
                break;
            case 0xb4:
                if (!saved) return false;
                state=stack[--saved];
                break;
            case 0x08: usage=size==4 ? value : (state.page<<16)|value; break;
            case 0xa0:
                if (!depth) panel=value==1 && usage==0x00ff0001;
                ++depth;
                break;
            case 0xc0:
                if (!depth) return false;
                if (--depth==0) panel=false;
                break;
            case 0x90:
                if (state.id==0x10) {
                    if (!panel || !state.bits || state.count>(targetBits-payload)/state.bits)
                        return false;
                    payload += state.count*state.bits;
                }
                break;
        }
        if ((tag & 0x0c)==0) usage=0;
    }
    return !saved && !depth && payload==targetBits;
}

namespace {
int verify(int fd) {
    hidraw_devinfo info{};
    if (ioctl(fd,HIDIOCGRAWINFO,&info)<0) return errno;
    if (info.bustype!=BUS_USB || info.vendor!=0x3633 || info.product!=0x0012) return ENODEV;
    int size=0;
    if (ioctl(fd,HIDIOCGRDESCSIZE,&size)<0) return errno;
    if (size<1 || size>HID_MAX_DESCRIPTOR_SIZE) return EPROTO;
    hidraw_report_descriptor descriptor{};
    descriptor.size=static_cast<unsigned>(size);
    if (ioctl(fd,HIDIOCGRDESC,&descriptor)<0) return errno;
    if (descriptor.size!=static_cast<unsigned>(size) ||
        !LinuxPanel::supportsDescriptor(descriptor.value,descriptor.size)) return EPROTO;
    return 0;
}
} // namespace

int LinuxPanel::probe() {
    if (fd>=0) return 0;
    namespace fs = std::filesystem;
    int error=ENODEV;
    std::error_code ec;
    for (fs::directory_iterator it("/sys/class/hidraw",ec), end; !ec && it!=end; it.increment(ec)) {
        const auto node=it->path().filename().string();
        if (!node.starts_with("hidraw") || node.size()==6 ||
            node.find_first_not_of("0123456789",6)!=std::string::npos) continue;
        // Avoid opening unrelated USB devices, even for identification.
        std::ifstream input(it->path()/"device/uevent");
        std::string line;
        bool match=false;
        while (std::getline(input,line)) {
            if (line=="HID_ID=0003:00003633:00000012") { match=true; break; }
        }
        if (!match) continue;
        const int candidate=::open(("/dev/"+node).c_str(),O_WRONLY|O_NONBLOCK|O_CLOEXEC|O_NOFOLLOW);
        if (candidate<0) { error=errno; continue; }
        // Recheck identity on the opened descriptor in case of hotplug.
        error=verify(candidate);
        if (!error) { fd=candidate; return 0; }
        ::close(candidate);
    }
    return ec && ec.value()!=ENOENT ? ec.value() : error;
}

int LinuxPanel::send(const Report& report) {
    if (report[0]!=0x10) return EINVAL;
    if (const int error=probe()) return error;
    ssize_t written;
    do { written=::write(fd,report.data(),report.size()); } while (written<0 && errno==EINTR);
    if (written==static_cast<ssize_t>(report.size())) return 0;
    const int error=written<0 ? errno : EIO;
    // A report must be sent atomically. Start the next attempt with a new fd.
    close();
    return error;
}

void LinuxPanel::close() noexcept {
    if (fd>=0) ::close(fd);
    fd=-1;
}
