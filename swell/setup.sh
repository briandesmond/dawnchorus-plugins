#!/bin/bash
set -e

echo "🎹 Setting up Swell CLAP Plugin..."

# Create directories
mkdir -p vendor

# Download SDKs
if [ ! -d "vendor/clap" ]; then
  echo "📦 Cloning CLAP SDK..."
  git clone https://github.com/free-audio/clap.git vendor/clap
else
  echo "✓ CLAP SDK already present"
fi

if [ ! -d "vendor/mts-esp" ]; then
  echo "📦 Cloning MTS-ESP SDK..."
  git clone https://github.com/ODDSound/MTS-ESP.git vendor/mts-esp
else
  echo "✓ MTS-ESP SDK already present"
fi

# Create build
mkdir -p build
cd build

# Configure and build
echo "🔨 Building..."
cmake -DCMAKE_BUILD_TYPE=Release ..
cmake --build . --config Release

echo ""
echo "✅ Build complete!"
echo ""
echo "📍 Plugin location: build/swell-clap.clap"
echo ""
echo "To install:"
echo "  rm -rf ~/Library/Audio/Plug-Ins/CLAP/swell-clap.clap"
echo "  cp -r build/swell-clap.clap ~/Library/Audio/Plug-Ins/CLAP/"
echo ""
echo "Then rescan plugins in Bitwig and look for 'Swell'"
