#!/bin/bash

docker run -d --name mongocxx_temp base/mongocxx-dev:latest sleep infinity
docker cp mongocxx_temp:/usr/local/mongocxx .
tar czf mongocxx-dev.tar.gz mongocxx/
docker rm -f mongocxx_temp
rm -rf mongocxx
