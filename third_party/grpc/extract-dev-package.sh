#!/bin/bash

docker run -d --name grpc_temp base/grpc-dev:latest sleep infinity
docker cp grpc_temp:/usr/local/grpc .
tar czf grpc-dev.tar.gz grpc/
docker rm -f grpc_temp
rm -rf grpc/
