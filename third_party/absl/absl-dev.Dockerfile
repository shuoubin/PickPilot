FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04 AS absl-dev

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

# 使用国内镜像源加速 apt 下载
RUN sed -i 's|archive.ubuntu.com|mirrors.ustc.edu.cn|g' /etc/apt/sources.list

WORKDIR /absl

RUN apt-get update && apt-get install -y \
    build-essential \
    pkg-config \
    cmake \
    curl \
    git \
    # 使用 gitee 镜像源克隆 abseil-cpp（上游：github.com/abseil/abseil-cpp）
    && git clone --depth 1 --branch 20260526.0 https://gitee.com/mirrors/abseil-cpp.git \
    && cd abseil-cpp \
    && cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_STANDARD=17 \
    -DCMAKE_INSTALL_PREFIX=/usr/local/absl \
    -DABSL_BUILD_TESTING=OFF \
    -DABSL_PROPAGATE_CXX_STD=ON \
    -DABSL_BUILD_SHARED_LIBS=OFF \
    && cmake --build build -- -j$(nproc) \
    && cmake --build build --target install \
    # 清理源码，减小镜像体积
    && rm -rf /absl \
    # 清理缓存，减小镜像体积
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*
