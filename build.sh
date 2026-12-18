#!/usr/bin/env bash

set -Eeuo pipefail

ROOT_DIR="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)"
BUILD_DIR="${ROOT_DIR}/build"

echo "=========================================="
echo " Reliable Agent Runtime - Build"
echo "=========================================="

echo "[1/2] Configuring CMake..."
cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}"

echo "[2/2] Building project..."
cmake --build "${BUILD_DIR}" --parallel

echo "=========================================="
echo " Build completed successfully."
echo " Executable: ${BUILD_DIR}/runtime-app"
echo "=========================================="
