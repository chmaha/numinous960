#include <dlfcn.h>
#include <stdint.h>

typedef struct { uint32_t platform; uint32_t version; } SkyBuildVersion;
typedef int (*SkyAvailabilityCheck) (uint32_t count, SkyBuildVersion versions[]);

int32_t __isPlatformVersionAtLeast (uint32_t platform, uint32_t major, uint32_t minor, uint32_t subminor)
{
    static SkyAvailabilityCheck check = 0;
    static int resolved = 0;
    if (! resolved)
    {
        check = (SkyAvailabilityCheck) dlsym (RTLD_DEFAULT, "_availability_version_check");
        resolved = 1;
    }
    if (! check) return 0;
    SkyBuildVersion v = { platform, (major << 16) | ((minor & 0xff) << 8) | (subminor & 0xff) };
    return check (1, &v);
}
