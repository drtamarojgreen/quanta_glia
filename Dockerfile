# Use an official Python runtime as a parent image
FROM python:3.10-slim


# Install git, which is required for cloning repositories
RUN apt-get update && apt-get install -y --no-install-recommends git && rm -rf /var/lib/apt/lists/*

# Set the working directory in the container
WORKDIR /app

# Copy the current directory contents into the container at /app
COPY . .

# Add the app directory to the python path
ENV PYTHONPATH=/app

# Repositories to clone into workspace/, as space-separated URLs:
#   docker build --build-arg REPOS="https://github.com/org/one.git https://github.com/org/two.git" .
ARG REPOS=""

RUN mkdir -p workspace && \
    cd workspace && \
    for repo in $REPOS; do \
        echo "Cloning ${repo}..." && \
        git clone --depth 1 "$repo" || exit 1; \
    done

# Sets the default command for the container. With no repositories it prints its usage.
# Pass a URL or a local path inside the container to run it:
#   docker run <image> python3 scripts/quanta_glia.py workspace/project
CMD ["python3", "scripts/quanta_glia.py"]
