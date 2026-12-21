# Code signing policy

Pulse 1.2.0 and the current GitHub Actions artifacts are **unsigned**.
The [release page](https://github.com/DoctorSteveZhou/Pulse/releases)
lists checksums for the portable ZIP and executable.

## Planned signing process

Pulse is seeking free code signing for future releases through the
[SignPath Foundation](https://signpath.org/). No certificate has been issued
for Pulse. The following attribution will apply only to releases explicitly
marked as signed through this program.

> Free code signing provided by [SignPath.io](https://about.signpath.io/),
> certificate by [SignPath Foundation](https://signpath.org/).

- Committer and reviewer — [DoctorSteveZhou](https://github.com/DoctorSteveZhou)
- Signing approver — [DoctorSteveZhou](https://github.com/DoctorSteveZhou)

The maintainer reviews external contributions, including changes to build
scripts and workflows. Only builds from reviewed source on GitHub-hosted
Windows runners are eligible for signing. The approver must check the
release tag, commit, test results and executable metadata before manually
approving each signing request. Pull requests cannot initiate signing.
Maintainers must use multi-factor authentication on GitHub and SignPath.

## Privacy

Pulse reads hardware counters and temperatures locally. It stores display
preferences in `%LOCALAPPDATA%\PulseWidget\settings.ini`. The app does not
send telemetry or upload hardware readings. This program will not transfer
any information to other networked systems unless specifically requested by
the user or the person installing or operating it.

The optional developer test recorder is excluded from portable builds.
Running it explicitly writes hardware models and sample data to a local
file. Do not include these files in public issue reports.

To remove Pulse, exit it from the tray, delete the extracted files and,
if you no longer want the saved preferences, remove the settings file.
