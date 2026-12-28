# cine
This filter reads the Cine files of Phantom high-speed cameras and develops their pictures: white balance, interpolation of the colours and curve of BT.709, in YUV 4:2:0, 8 bits.

| Read | Not read |
|---|---|
| grey, BGR and Bayer pictures, with 8 bits or up to 16; samples packed on 10 or 12 bits | JPEG compression by LEAD, sensors with four colours, the curve, matrix and cut that the viewer of Phantom adds |

Pictures are played at the speed that the file asks for, or 25 in a second: at the speed of the camera
they would last an instant.

8-bit pictures are shown as they are. The others are linear: they get the white balance of the file and
the curve of BT.709. Samples packed on 10 bits follow a curve of the camera, taken here as a square
root, which is an approximation.

The samples are identical to those of ffmpeg on a file of a camera (8 bits, Bayer) and on two made
for the tests (8 and 12 bits). Packed samples, which ffmpeg does not unpack, were only tried on a file
made for the tests.

## Requirements

[CMake](https://cmake.org/) is used as a build system. To install it, follow
[Debian build instructions](developing_in_debian.md).

[Emscripten SDK](https://emscripten.org/) is required for building
WebAssembly artifacts. To install it, follow the
[Download and Install](https://emscripten.org/docs/getting_started/downloads.html)
guide:

```bash
cd $OPT

# Get the emsdk repo.
git clone https://github.com/emscripten-core/emsdk.git

# Enter that directory.
cd emsdk

# Download and install the latest SDK tools.
./emsdk install latest

# Make the "latest" SDK "active" for the current user. (writes ~/.emscripten file)
./emsdk activate latest
```

## Building the accessor

```bash
# Setup EMSDK and other environment variables. In practice EMSDK is set to be
# $OPT/emsdk.
source $OPT/emsdk/emsdk_env.sh

# Assuming you are in the root level of the cloned repo :
emcmake cmake .
emmake make
```

Once built, you can use and distribute cine_1.wasm with your universal tags.

## Documentation

For more details, please visit our documentation at https://bevara.com/documentation/develop/.
