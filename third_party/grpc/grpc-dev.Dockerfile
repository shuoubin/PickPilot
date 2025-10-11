FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04 AS grpc-dev

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

# 设置 gRPC 版本
ARG GRPC_VERSION=v1.75.1

# 安装基础工具
RUN apt-get update && apt-get install -y \
    build-essential \
    autoconf \
    libtool \
    pkg-config \
    cmake \
    git \
    unzip \
    # 从源码克隆、编译并安装 gRPC 和 Protobuf
    # 安装到 /usr/local/grpc 目录下，这是标准位置
    && git clone --recurse-submodules -b ${GRPC_VERSION} https://github.com/grpc/grpc /grpc \
    && cd /grpc \
    && mkdir -p cmake/build && cd cmake/build \
    && cmake ../.. \
    -DCMAKE_BUILD_TYPE=Release \
    -DgRPC_INSTALL=ON \
    -DgRPC_BUILD_TESTS=OFF \
    -DCMAKE_INSTALL_PREFIX=/usr/local/grpc \
    && make -j$(nproc) \
    && make install \
    && ldconfig \
    # 清理源码，减小镜像体积
    && rm -rf /grpc \
    # 清理缓存，减小镜像体积
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*