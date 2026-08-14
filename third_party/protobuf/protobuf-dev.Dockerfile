FROM registry.jihulab.com/yincheng/greenseer/base:absl-dev AS absl
FROM registry.jihulab.com/yincheng/greenseer/base:ubuntu_22.04 AS protobuf-dev

# 避免时区交互提示
ENV DEBIAN_FRONTEND=noninteractive

# 使用国内镜像源加速 apt 下载
RUN sed -i 's|archive.ubuntu.com|mirrors.ustc.edu.cn|g' /etc/apt/sources.list

# 复用 absl-dev 镜像编译好的 abseil（protobuf 运行时依赖 abseil）
COPY --from=absl /usr/local/absl/ /usr/local/absl/

WORKDIR /protobuf

RUN apt-get update && apt-get install -y \
    build-essential \
    pkg-config \
    zlib1g-dev \
    cmake \
    curl \
    git \
    # 使用 gitcode 镜像源克隆 protobuf（上游：github.com/protocolbuffers/protobuf）
    && git clone --depth 1 --branch v35.1 https://gitcode.com/gh_mirrors/pr/protobuf.git \
    && cd protobuf \
    && cmake -S . -B build \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX=/usr/local/protobuf \
    -DCMAKE_PREFIX_PATH=/usr/local/absl \
    -Dprotobuf_BUILD_TESTS=OFF \
    -Dprotobuf_BUILD_SHARED_LIBS=OFF \
    -Dprotobuf_ABSL_PROVIDER=package \
    && cmake --build build -- -j$(nproc) \
    && cmake --build build --target install \
    # 清理源码，减小镜像体积
    && rm -rf /protobuf \
    # 清理缓存，减小镜像体积
    && apt-get clean \
    && rm -rf /var/lib/apt/lists/*
