#!/bin/bash

# Build and run the AppImage in Docker
# Usage: ./build-and-run.sh [build-only|build-and-run]

set -e

# Colors
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Configuration
APPIMAGE_TOOL="${APPIMAGE_TOOL:-/usr/bin/appimagetool}"
APPIMAGE="${APPIMAGE:-$HOME/spotlight/rsut/rsut.AppImage}"
CONTAINER_NAME="rust-spotlight"

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Colors for output
RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

# Check if cargo build exists
if [ ! -f "/home/sanjaim/.cargo/bin/cargo" ]; then
    echo -e "${RED}✗ Cargo not found in $HOME/.cargo/bin/${NC}"
    echo -e "${YELLOW}Please install Rust first: rustup${NC}"
    exit 1
fi

# Check if appimagetool exists
if [ ! -f "$APPIMAGE_TOOL" ]; then
    echo -e "${YELLOW}appimagetool not found. Please install AppImageKit with: ${APPIMAGE_TOOL} install${NC}"
    exit 1
fi

# Check if Docker is running
if ! docker info > /dev/null 2>&1; then
    echo -e "${RED}✗ Docker not running. Please start Docker first.${NC}"
    exit 1
fi

# Check if cargo build exists
if [ ! -f "/home/sanjaim/.cargo/bin/cargo" ]; then
    echo -e "${RED}✗ Cargo not found in $HOME/.cargo/bin/${NC}"
    echo -e "${YELLOW}Please install Rust first: ${APPIMAGE_TOOL} install${NC}"
    exit 1
fi

# Check if appimagetool exists
if [ ! -f "$APPIMAGE_TOOL" ]; then
    echo -e "${YELLOW}appimagetool not found. Please install AppImageKit with: ${APPIMAGE_TOOL} install${NC}"
    exit 1
fi

# Build the application
echo -e "${BLUE}Building application...${NC}"
if [ -z "$BUILD_APPIMAGE" ]; then
    echo -e "${YELLOW}Building for all users...${NC}"
    BUILD_APPIMAGE=1
else
    echo -e "${YELLOW}Building for user: ${BUILD_APPIMAGE}...${NC}"
fi

# Build with release mode
if [ -z "$BUILD_DEBUG" ]; then
    echo -e "${YELLOW}Building release...${NC}"
    if [ -z "$BUILD_APPIMAGE" ]; then
        BUILD_APPIMAGE=1
    fi
    BUILD_DEBUG=0

    if [ -z "$BUILD_APPIMAGE" ]; then
        cargo build --release --manifest-path Cargo.toml 2>&1 | tee /tmp/cargo-build.log

        if [ $? -eq 0 ]; then
            echo -e "${GREEN}✓ Build successful${NC}"
        else
            echo -e "${RED}✗ Build failed${NC}"
            cat /tmp/cargo-build.log
            exit 1
        fi
    else
        cargo build --debug --manifest-path Cargo.toml 2>&1 | tee /tmp/cargo-build-debug.log

        if [ $? -eq 0 ]; then
            echo -e "${GREEN}✓ Build successful${NC}"
        else
            echo -e "${RED}✗ Build failed${NC}"
            cat /tmp/cargo-build-debug.log
            exit 1
        fi
    fi
else
    echo -e "${YELLOW}Debug build...${NC}"
    cargo build --debug --manifest-path Cargo.toml 2>&1 | tee /tmp/cargo-build-debug.log

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ Build successful${NC}"
    else
        echo -e "${RED}✗ Build failed${NC}"
        cat /tmp/cargo-build-debug.log
        exit 1
    fi
fi

# Create AppImage
echo -e "${YELLOW}Creating AppImage...${NC}"
APPIMAGE_PATH="$APPIMAGE_TOOL/build"

if [ -z "$BUILD_APPIMAGE" ]; then
    echo -e "${YELLOW}Running build for all users...${NC}"
    BUILD_APPIMAGE=1
fi

if [ -z "$BUILD_APPIMAGE" ]; then
    if [ -z "$BUILD_DEBUG" ]; then
        echo -e "${YELLOW}Building release...${NC}"
        BUILD_DEBUG=0
    fi
    echo -e "${YELLOW}Building release...${NC}"
    $APPIMAGE_PATH \
        --output="$APPIMAGE" \
        --strip="$APPIMAGE" \
        --no-stdin \
        "/appspotlight/target/release/rsut"

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ AppImage created successfully${NC}"
        echo -e "${GREEN}AppImage location: ${APPIMAGE}${NC}"
        echo -e "${GREEN}========================================${NC}"
        echo -e "${GREEN}  Build complete!${NC}"
        echo -e "${GREEN}========================================${NC}"
    else
        echo -e "${RED}✗ AppImage creation failed${NC}"
        echo -e "${YELLOW}Please check the above output for details${NC}"
    fi
else
    echo -e "${YELLOW}Building debug...${NC}"
    $APPIMAGE_PATH \
        --output="$APPIMAGE" \
        --strip="$APPIMAGE" \
        --no-stdin \
        "/appspotlight/target/debug/rsut"

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ AppImage created successfully${NC}"
        echo -e "${GREEN}========================================${NC}"
        echo -e "${GREEN}  Build complete!${NC}"
        echo -e "${GREEN}========================================${NC}"
    else
        echo -e "${RED}✗ AppImage creation failed${NC}"
        echo -e "${YELLOW}Please check the above output for details${NC}"
    fi
fi

# Copy AppImage to home directory
echo -e "${YELLOW}Copying AppImage to home directory...${NC}"
if [ -z "$BUILD_APPIMAGE" ]; then
    BUILD_APPIMAGE=1
fi

if [ -z "$BUILD_APPIMAGE" ]; then
    # Copy to home directory
    if [ -z "$BUILD_DEBUG" ]; then
        echo -e "${YELLOW}Building release...${NC}"
        BUILD_DEBUG=0
    fi
    $APPIMAGE_PATH \
        --output="$HOME/spotlight/rsut/rsut.AppImage" \
        --strip="$HOME/spotlight/rsut/rsut.AppImage" \
        --no-stdin \
        "/appspotlight/target/release/rsut"

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ AppImage copied to home directory${NC}"
        echo -e "${GREEN}AppImage location: ${HOME/spotlight/rsut/rsut.AppImage}${NC}"
        echo -e "${GREEN}========================================${NC}"
        echo -e "${GREEN}  Build complete!${NC}"
        echo -e "${GREEN}========================================${NC}"
    else
        echo -e "${RED}✗ AppImage creation failed${NC}"
        echo -e "${YELLOW}Please check the above output for details${NC}"
    fi
else
    echo -e "${YELLOW}Building debug...${NC}"
    $APPIMAGE_PATH \
        --output="$HOME/spotlight/rsut/rsut.AppImage" \
        --strip="$HOME/spotlight/rsut/rsut.AppImage" \
        --no-stdin \
        "/appspotlight/target/debug/rsut"

    if [ $? -eq 0 ]; then
        echo -e "${GREEN}✓ AppImage copied to home directory${NC}"
        echo -e "${GREEN}AppImage location: ${HOME/spotlight/rsut/rsut.AppImage}${NC}"
        echo -e "${GREEN}========================================${NC}"
        echo -e "${GREEN}  Build complete!${NC}"
        echo -e "${GREEN}========================================${NC}"
    else
        echo -e "${RED}✗ AppImage creation failed${NC}"
        echo -e "${YELLOW}Please check the above output for details${NC}"
    fi
fi

# Clean up
echo -e "${YELLOW}Cleaning build artifacts...${NC}"
rm -rf "/appspotlight/.cargo/build"
rm -f "$APPIMAGE"

echo -e "${GREEN}Build completed!${NC}"
echo -e "${GREEN}========================================${NC}"
echo "  AppImage copied to: ${HOME/spotlight/rsut/rsut.AppImage}${NC}"
echo -e "${GREEN}========================================${NC}"
