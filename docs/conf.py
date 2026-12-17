# Configuration file for the Sphinx documentation builder.
#
# For the full list of built-in configuration values, see the documentation:
# https://www.sphinx-doc.org/en/master/usage/configuration.html

# -- Project information -----------------------------------------------------
# https://www.sphinx-doc.org/en/master/usage/configuration.html#project-information

project = 'CppInterOp'
copyright = '2023, Vassil Vassilev'
author = 'Vassil Vassilev'
release = 'Dev'

# -- General configuration ---------------------------------------------------
# https://www.sphinx-doc.org/en/master/usage/configuration.html#general-configuration

extensions = []

templates_path = ['_templates']
exclude_patterns = ['_build', 'Thumbs.db', '.DS_Store']



# -- Options for HTML output -------------------------------------------------
# https://www.sphinx-doc.org/en/master/usage/configuration.html#options-for-html-output

html_theme = 'alabaster'

html_theme_options = {
    "github_user": "compiler-research",
    "github_repo": "CppInterOp",
    "github_banner": True,
    "fixed_sidebar": True,
}

highlight_language = "C++"

todo_include_todos = True

mathjax_path = "https://cdn.jsdelivr.net/npm/mathjax@3/es5/tex-mml-chtml.js"

# Add latex physics package
mathjax3_config = {
    "loader": {"load": ["[tex]/physics"]},
    "tex": {"packages": {"[+]": ["physics"]}},
}

import os
CPPINTEROP_ROOT = os.path.abspath('..')
html_extra_path = [CPPINTEROP_ROOT + '/build/docs/']

import subprocess
command = 'mkdir {0}/build; cd {0}/build; cmake ../ -DClang_DIR=/usr/lib/llvm-21/build/lib/cmake/clang\
         -DLLVM_DIR=/usr/lib/llvm-21/build/lib/cmake/llvm -DCPPINTEROP_ENABLE_DOXYGEN=ON\
         -DCPPINTEROP_INCLUDE_DOCS=ON'.format(CPPINTEROP_ROOT)
command_emscripten = r"""
set -e

wget -v https://github.com/Kitware/CMake/releases/download/v4.4.6/cmake-4.4.6-linux-x86_64.tar.gz
pigz -dc cmake-4.4.6-linux-x86_64.tar.gz | tar -xvf -
export PATH="$PWD/cmake-4.4.6-linux-x86_64/bin/:$PATH"
 
cd ../../;
curl -L https://micro.mamba.pm/api/micromamba/linux-64/latest | tar -xvj bin/micromamba;
export PATH="$PWD/bin:$PATH";
export MAMBA_EXE="$PWD/bin/micromamba";
export MAMBA_ROOT_PREFIX="$(cd ../.. && pwd)/conda";
__mamba_setup="$("$MAMBA_EXE" shell hook --shell bash --root-prefix "$MAMBA_ROOT_PREFIX" 2> /dev/null)";
eval "$__mamba_setup";
alias micromamba="$MAMBA_EXE";

git clone https://github.com/emscripten-core/emsdk.git {0}/emsdk
{0}/emsdk/emsdk install 6.0.8
{0}/emsdk/emsdk activate 6.0.8

cd {0}/emsdk/

export PATH="{0}/emsdk/upstream/emscripten:$PATH"
export SYSROOT_PATH="{0}/emsdk/upstream/emscripten/cache/sysroot"

export ARTIFACT_URL=$(
    curl -fsSL \
        "https://api.github.com/repos/compiler-research/ci-workflows/releases/tags/cache" |
    jq -r '
        .assets[]
        | select(.name | startswith("llvm-wasm-23-emsdk6.0.8-ubuntu-24.04-x86_64"))
        | select(.name | endswith(".tar.zst"))
        | select(.name | endswith(".ccache.tar.zst") | not)
        | [.created_at, .name, .size, .browser_download_url]
        | @tsv
    ' |
    sort -r |
    head -1 |
    cut -f4
)

export ARTIFACT_PATH="{0}/build/llvm-wasm-artifact.tar.zst"

curl -fL "$ARTIFACT_URL" -o "$ARTIFACT_PATH"
tar --zstd -xvf "$ARTIFACT_PATH" -C "{0}" --exclude="install/native_build"

cd {0}

micromamba create \
    -f environment-wasm.yml \
    --platform=emscripten-wasm32 \
    -c https://prefix.dev/emscripten-forge/6x \
    -c https://prefix.dev/conda-forge \
    -y

eval "$(micromamba shell hook --shell=bash)"
micromamba activate CppInterOp-wasm

export PREFIX="$CONDA_PREFIX"
export CMAKE_PREFIX_PATH="$PREFIX"
export CMAKE_SYSTEM_PREFIX_PATH="$PREFIX"
export LLVM_BUILD_DIR="{0}/install/build"

mkdir cd {0}/build_emscripten/
cd {0}/build_emscripten/

emcmake cmake -G Ninja -DCMAKE_BUILD_TYPE=Release           \
                -DLLVM_DIR=$LLVM_BUILD_DIR/lib/cmake/llvm   \
                -DLLD_DIR=$LLVM_BUILD_DIR/lib/cmake/lld     \
                -DClang_DIR=$LLVM_BUILD_DIR/lib/cmake/clang \
                -DBUILD_SHARED_LIBS=OFF                      \
                -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ON      \
                -DCMAKE_INSTALL_PREFIX=$PREFIX              \
                -DSYSROOT_PATH=$SYSROOT_PATH                \
                -DCPPINTEROP_ENABLE_TESTING=OFF             \
                ../

emmake ninja install

cd {0}

git clone --depth=1 \
    https://github.com/compiler-research/xeus-cpp.git \
    {0}/xeus-cpp

mkdir {0}/xeus-cpp/build

cd {0}/xeus-cpp/build

export LLVM_VERSION="23"

emcmake cmake -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_PREFIX_PATH="$PREFIX" \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_FIND_ROOT_PATH_MODE_PACKAGE=ON \
    -DXEUS_CPP_RESOURCE_DIR="$LLVM_BUILD_DIR/lib/clang/$LLVM_VERSION" \
    -DSYSROOT_PATH="$SYSROOT_PATH" \
    -DXEUS_CPP_BUILD_TESTS=OFF \
    -DCMAKE_SHARED_LINKER_FLAGS=-L$LLVM_BUILD_DIR/lib \
    -DCMAKE_EXE_LINKER_FLAGS=-L$LLVM_BUILD_DIR/lib \
    -DCMAKE_MODULE_LINKER_FLAGS=-L$LLVM_BUILD_DIR/lib \
    {0}/xeus-cpp/

emmake ninja install

cd {0}

micromamba create \
    -n xeus-lite-host \
    jupyterlite-core \
    jupyterlite-xeus \
    jupyter_server \
    jupyterlab \
    notebook \
    python-libarchive-c \
    -c conda-forge \
    -y

micromamba activate xeus-lite-host

python -m pip install jupyterlite-xeus jupyter_server

jupyter lite build \
    --XeusAddon.prefix="$PREFIX" \
    --contents xeus-cpp/notebooks/xeus-cpp-lite-demo.ipynb \
    --contents xeus-cpp/notebooks/tinyraytracer.ipynb \
    --contents xeus-cpp/notebooks/images/marie.png \
    --contents xeus-cpp/notebooks/audio/audio.wav \
    --XeusAddon.mounts="$PREFIX/share/xeus-cpp/tagfiles:/share/xeus-cpp/tagfiles" \
    --XeusAddon.mounts="$PREFIX/etc/xeus-cpp/tags.d:/etc/xeus-cpp/tags.d" \
    --output-dir "$READTHEDOCS_OUTPUT/html/xeus-cpp"

""".format(CPPINTEROP_ROOT)
subprocess.call(command, shell=True)
subprocess.run(['bash', '-c',command_emscripten], check=True)
# Generate .inc files so doxygen can find the API declarations in CppInterOp.h.
subprocess.call('cmake --build {0}/build --target CppInterOpTableGen'.format(CPPINTEROP_ROOT), shell=True)
subprocess.call('doxygen {0}/build/docs/doxygen.cfg'.format(CPPINTEROP_ROOT), shell=True)
