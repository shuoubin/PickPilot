FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04 AS mongocxx-dev

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

WORKDIR /mongodb

RUN apt-get update && apt-get install -y \
    build-essential \
    pkg-config \
    zlib1g-dev \
    libssl-dev \
    cmake \
    curl \
    git \
    && curl -OL https://github.com/mongodb/mongo-cxx-driver/releases/download/r4.1.2/mongo-cxx-driver-r4.1.2.tar.gz \
    && tar -xzf mongo-cxx-driver-r4.1.2.tar.gz \
    && cd mongo-cxx-driver-r4.1.2/build \
    && cmake .. \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_CXX_STANDARD=17 \
    -DCMAKE_INSTALL_PREFIX=/usr/local/mongocxx \
    && cmake --build . \
    && cmake --build . --target install \
    # 清理源码，减小镜像体积
    && rm -rf /mongodb \
    # 清理缓存，减小镜像体积
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*