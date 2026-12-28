## GTK CI infrastructure

GTK uses different CI images depending on platform and jobs.

The CI images are Docker containers, generated either using `docker` or
`podman`, and pushed to the GitLab [container registry][registry].

Each Docker image has a tag composed of two parts:

 - `${image}`: the base image for a given platform, like "fedora" or
   "debian-stable"
 - `${number}`: an incremental version number, or `latest`

See the [container registry][registry] for the available images for each
branch, as well as their available versions.

Note that using `latest` as version number will overwrite the most
recently uploaded image in the registry.

### Checklist for Updating a CI image

 - [ ] Update FDO_DISTRIBUTION_VERSION if needed
 - [ ] Update FDO_DISTRIBUTION_PACKAGES with the dependencies
 - [ ] Update FDO_DISTRIBUTION_EXEC with new image setup commands
 - [ ] Bump BASE_TAG
 - [ ] Commit
 - [ ] Open a merge request with your changes and let it run

### Checklist for Adding a new CI image

 - [ ] Add a new `container:{platform}` job in the `prepare` stage, see
   others for reference. This job must extend
   `.fdo.container-build@{distro}@{arch}` directly or indirectly
 - [ ] Add a `.distribution.{platform}` job extending
   `.fdo.distribution-image@{distro}`
 - [ ] Make every job using this image extend `.distribution.{platform}`
   and need `container:{platform}`
 - [ ] Commit
 - [ ] Open a merge request with your changes and let it run

### Checklist for Adding a new dependency to a CI image

Our images are layered, and the base (called fedora-base) contains
all the rpm payload. Therefore, adding a new dependency is a 2-step
process:

 1. [ ] Build and upload fedora-base:$version+1
 1. [ ] Build and upload fedora:$version+1 based on fedora-base:version+1

[registry]: https://gitlab.gnome.org/GNOME/gtk/container_registry

## iOS jobs

The `ios` stage cross-compiles the GTK4 demo for iOS on Linux and verifies the
resulting `.ipa` in the iOS simulator:

 - `container:ios` builds the Debian-based container image with the Linux iOS
   toolchain prerequisites; `.distribution.ios` consumes it.
 - `ios:build` runs `.gitlab-ci/ios-build.sh` with xtool and produces
   `Gtk4Demo.ipa` (resources and build scripts live in `build-aux/ios/`).
 - `ios:test:cairo` extends the `.ios-test` template, runs
   `.gitlab-ci/test-ios.sh` with `GSK_RENDERER=cairo` on x86Sim, and publishes
   the verification report, JUnit result and simulator screenshot as job
   artifacts.

The jobs run automatically on `main` and marge-bot pipelines and are manual
elsewhere, matching the Android bundles.

### CI variables

 - `GITCODE_TOKEN` (masked) or `XCODE_XIP_URL`: required to obtain
   `Xcode_27.1.xip`, either from the GitCode release mirror or a direct URL.
 - `XCODE_XIP_SHA256`: optional checksum for the downloaded Xcode archive.
 - `GTK_IOS_GH_MIRROR`: optional GitHub release proxy mirror used for x86Sim
   and other downloads (defaults to `https://gh-proxy.com/https://github.com`).

### Runner requirements

The iOS jobs need an x86_64 Linux runner with:

 - unprivileged user namespaces enabled (x86Sim runs the iOS simulator with
   Darling in user-namespace mode);
 - at least 8 GB of RAM and 30 GB of free disk space for the toolchain, the
   iOS simulator runtime and the cross-build tree;
 - outbound network access, or a local mirror configured through the variables
   above.

Unlike the Android jobs, the simulator runtime is large and is fetched per
job unless the runner keeps `_ios_build/x86sim` between runs. Add
`GITCODE_TOKEN` in the project's CI/CD settings before enabling the manual
jobs on branches.
