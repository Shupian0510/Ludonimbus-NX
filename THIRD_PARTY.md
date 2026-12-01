# Third-party software

`ludonimbus.nro` is linked with these libraries from devkitPro's Switch packages:

| Library | Licence | Source |
|---|---|---|
| libnx | ISC | https://github.com/switchbrew/libnx |
| mbedTLS 2.28 | Apache-2.0 | https://github.com/Mbed-TLS/mbedtls |
| curl | curl (MIT-style) | https://curl.se |
| jansson | MIT | https://github.com/akheron/jansson |
| zlib | zlib | https://zlib.net |
| GLFW, Mesa (graphics) | zlib, MIT | https://www.glfw.org, https://mesa3d.org |

The screens are built with [borealis](https://github.com/xfangfang/borealis) (Apache-2.0, `library/borealis`), which brings:

| Part | Licence |
|---|---|
| nanovg | zlib |
| yoga | MIT |
| fmt | MIT |
| tinyxml2 | zlib |
| tweeny | MIT |
| nlohmann/json | MIT |
| stb_image (in nanovg) | MIT / public domain |
| libretro-common (parts) | MIT |
| switch-libpulsar | MIT |
| Material Icons font | Apache-2.0 |

`resources/certs/cacert.pem` is Mozilla's list of certificate authorities (MPL-2.0), as Ubuntu ships it in `ca-certificates`; the app checks the clouds' HTTPS certificates against it.

The full licence texts are in devkitPro's installation (`/opt/devkitpro/licenses`), in `library/borealis` and at the sources above.
