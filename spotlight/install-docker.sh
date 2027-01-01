#!/bin/bash

# Install Docker and docker-compose using su wrapper
# This avoids credential leakage with sudo

echo "Installing Docker and docker-compose..."

# Create a temporary user and group
TEMP_USER=$(mktemp -d)
TEMP_GROUP=$(mktemp -d)

# Create user and group
su -s /bin/bash -c "mkdir -p /tmp/docker-user" < $TEMP_USER
su -s /bin/bash -c "groupadd -g 1000 docker" < $TEMP_GROUP
su -s /bin/bash -c "su -c 'apt-get update && apt-get install -y docker.io docker-compose' < $TEMP_USER"

# Cleanup
rm -rf $TEMP_USER $TEMP_GROUP

echo "Docker installed successfully!"
