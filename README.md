# Jira Tasklet

A native Windows desktop client for personal Jira tasks, built with the Win32 API.
No third-party UI or runtime libraries are required.

Version: **0.10.7**.

In **Settings → General → Issue folders**, turn on **Find issue folders automatically**
and select one root such as `D:\ExampleProjects`. Automatic matching is off by default,
including on upgrades with a previously saved path. Turning it off keeps that
path and all manual links. The folder manager and drag and drop remain available.
Tasklet matches folders one level at a time, starting with direct children.
It stops at the first matching level, up to four levels below the selected root.
Within that level, an issue key takes priority over the folder title. Multiple
matches or a partial title match in a subfolder require a choice.
Drag a folder from Explorer onto a task in the main list to link it manually.
Manual links take priority and remain when you clear the search root.
The background scan skips hidden, system and reparse entries and stops at
keyed project folders and common media, render and autosave directories.
If the scan is incomplete (including the 12,000-folder limit), the manager
shows a warning. Matches at or below the first incomplete level need confirmation.

**Statistics** opens next to My plan or from the timer context menu.
**Summary** opens with the current year's Done and Canceled totals, cancellation share,
monthly chart and top three reporters. Pick a status and a month to inspect
the reporter ranking, then open the matching tasks. The striped current month
counts toward totals. Highs and lows use finished months from the first known
closure, including quiet months, starting in January if earlier years have history.
**Tasks** and **Tasklet tracking** support a Monday–Sunday week, calendar month, rolling six months,
custom dates (inclusive), and calendar year. Tasklet remembers the interval
and the custom dates. Each tab has its own status filter, also applied to copied reports.
Tasks opens with All closed. Tasklet tracking opens with All statuses.
Ctrl+F focuses the search field. Search by task key or name on either tab.
Tasks also shows the Jira reporter and includes their display name in search and reports.
Select **By reporter** to rank reporters by Done tasks in the filtered list.
Canceled and other statuses are counted separately. Click a name to inspect
the issues, or copy the breakdown with **Copy report**. Missing names appear
in a separate group. Tasklet uses Jira account identifiers when available,
falling back to the displayed name if Jira only provides that field.
Hover over a row to read the full name and creation date in a narrow window.
Esc clears the query first. Local tracking totals follow the search.

Summary shows totals for the current calendar year starting January 1.
Done and Canceled each have their own total and averages. Done + Canceled combines
the two counts before rounding. Other closed statuses remain in the task list
and are counted separately in copied reports. Changing the list period, search
or status filter leaves the yearly overview unchanged.
The date comes from Jira resolutiondate or, if missing, the last verified
transition into the current closed status. Issues with no confirmed date
are flagged and excluded. Select All statuses for a current period to include ongoing and review tasks.
Weekly and monthly averages use only full Monday–Sunday weeks and full calendar
months that have ended within this year, including periods with zero issues.
Hover over an annual total to see the exact date ranges and calculations. A dash means
there is no full period yet or a closing date is missing for that row.

Tasklet tracking shows only time recorded by Tasklet on this PC. Each bar and
percentage represents a share of the filtered total for the selected dates.
The view and copied report identify the local source and start date.
Tasklet estimates time while it runs with exactly one assigned In Progress
issue. Tracking pauses after five minutes without input and resumes on input.
Lock, suspend, failed sync and ambiguous status also stop tracking.
Changes made in Jira take effect on refresh. Daily totals are independent of
the workday timer and are kept per account using Windows DPAPI for 106 weeks.
Tasklet never sends time records to Jira.

Tasklet sends Windows notifications for enabled Jira events even when the
main window has focus, with or without the desktop widget.
Jira alerts use a short, soft sound when Windows reports a notification is
shown. Preview or disable it in Settings → Notifications. Several events in
one refresh share a single alert. App update announcements remain silent.
When a changed issue is still assigned to you, Tasklet can recover a transfer
and return between refreshes from the available Jira changelog. Missing or
restricted history can leave intermediate changes unreported. The footer
shows the last successful refresh time on failure when available.

**My plan** opens from the timeline icon next to the timer in the main window.
It lists open issues assigned to the signed-in user, including those without dates.
An inline notice identifies unavailable plan fields separately from empty dates.
The timeline spans Target start through Target end, inclusive. The due date in the
main list comes from a separate Jira field. Full plan fits all dated issues on
the timeline. Long gaps without tasks can be collapsed, marked by //.
Rows follow the main list's sort order, including pinned and dimmed tasks.
Main window filters and search do not hide issues in the plan.
Selecting a row keeps the dates in view. In the 2- and 4-week
views, use Show to jump to an issue outside the visible range. The issue key opens Jira.

Application updates show release notes before downloading, byte-based progress and a separate verification phase. Downloads can be cancelled; installation remains a user action.

External status changes retain an unobtrusive local dot until the detail card is opened.
After a restart, the first successful refresh compares statuses with the previous
verified snapshot for the same account, if available. A comparison detects the
net change and cannot reconstruct every intermediate transition.
Confirmed local status changes, including Done, clear the old dot automatically.
Marks survive restarts, are account/server scoped, and require no additional Jira reads.

Due cells, including empty ones, support the ordinary task-row interaction;
task titles show a hand cursor. Right-click date/bar switching is preserved.

In Progress switching now combines the row lift and amber fill into one continuous
reaction. Previous active rows show pending Jira synchronization without a second
yellow active highlight; their actual status still comes from Jira.

[История изменений / Changelog](CHANGELOG.md)

Features include task search and sorting, assigned/reported scopes, status filters,
Jira workflow transitions, encrypted local notes and completion templates, Jira
comments with unread indicators, detachable panels, a workday timer, tray controls,
and Russian/English interfaces with light/dark themes. Version 0.9.30 adds manual
native updates, own-comment author labels, and incoming/outgoing
scope icons. Two permanent incoming/outgoing buttons use quiet selection styling,
with per-scope update counters, detailed tooltips and stable toolbar geometry.
Search is left-aligned; the scope glyphs and counters share a compact 14-DIP size.
Visible unread comment icons have a light blue fill and two gentle local movements
every six seconds until read, without additional Jira polling.

Version 0.9.31 adds persistent task bookmarks, modeless task completion with bright
rating stars and confirmed-status row feedback, comment/status tray alerts,
comment images and a native viewer, avatars with a scoped cache, and compact
notification settings with a separate Advanced window. Jira refresh intervals
cannot be shorter than 15 minutes. Search stays intact when using bookmarks;
checkbox captions follow the active theme. Completion feedback never substitutes
an operation label for the actual Jira status or automatically retries a POST.

## Updates

Version 0.9.32 renames the app to Jira Tasklet and adds dimmed tasks, optional
All/Done tabs, due dates with an optional time bar, task-title/link copying,
animated task switching, updated settings and a continuous workday timer.
Jira polling now uses a paginated revision index with changed-detail batches,
serialized requests and rate-limit cooldown. A DPAPI-encrypted snapshot cache
reduces detail loading after restarts; interface changes do not trigger Jira reads.
Automatic refresh pauses on Windows lock/sleep by default. Token fragments and
local token labels are not displayed; credentials stay in Windows Credential Manager.

The app checks stable releases in this repository shortly after startup and then
at the interval selected in Settings → Jira (15–45 minutes, default 30).
It defers while the computer is locked/asleep or Jira/account/updater work is busy.
Diagnostics record check times, outcomes and whether Windows accepted the notice.
The desktop notification widget can stay visible while the main window is open.
The widget lists your In Progress tasks first, then Upload project and In Review.
Up to five rows are visible. Scroll for more while the first In Progress task
stays pinned. Upload project and In Review do not start time tracking. Click a task or choose
**… → Open Tasklet** to bring the main window back.
Drag it to an edge or corner of the usable screen to dock it. Choose
**… → Notification history** at any time. When notifications are enabled,
the feed opens for new events and unread events restored at startup.
New events reveal the top of the feed and expand all issue groups.
Click a group heading to collapse it until the next arrival.
The bell collapses it until the next event. With notifications enabled and no
pending alerts, the bell also opens history. Viewing
history preserves unread notifications. The event column fits the event names
in the search results, leaving the remaining width for issue details.
One quiet Windows notice is shown per newer version; clicking it opens About.
Use Settings → About → Update for manual checking, download and confirmed installation.
Older versions require their existing Check for updates action once to obtain 0.9.33.
Download and installation are separate actions. Installation asks for confirmation
and restarts the app only after its draft/state-safety checks pass. The old EXE is
retained under a unique backup name; settings, encrypted notes, credentials and the
original workday timer start remain in their existing locations.

Versions up to 0.9.29 need a one-time manual bootstrap: close the app normally
after saving notes and clearing/sending comment drafts, back up its EXE and settings,
then place the release asset `Jira.Task.Manager.exe` in the existing application
folder as `Jira Task Manager.exe`. Keep existing shortcuts targeting that filename.
Publishing a release does not update an already-running 0.9.29 by itself.

The updater requires the release asset's SHA-256 digest, matching version and x64
PE metadata. HTTPS and the GitHub repository owner establish channel trust;
the digest verifies consistency with GitHub's asset, not an independent author
signature. No automatic elevation or bypass of Windows protections is used.

## Build and test

Use Windows and Zig **0.16.0**, unpacked to `.tools/zig-x86_64-windows-0.16.0/`
at the repository root. In PowerShell:

```powershell
& '.\Jira Task Manager\test.ps1'
& '.\Jira Task Manager\build.ps1'
```

Output: `Jira Task Manager/bin/Jira Task Manager.exe`.
See the application README for detailed behavior and storage information.

## Compatibility and privacy

The display name is Jira Tasklet. The executable remains `Jira Task Manager.exe` and
the update channel keeps its existing asset names for compatibility. Internal storage remains
under `%LOCALAPPDATA%/Task Manager` so existing settings, encrypted notes,
completion templates and the workday timer stay intact. Jira tokens remain in
Windows Credential Manager; they are not stored in this repository.

Build output, local settings, diagnostic logs, backups and shortcuts are excluded.
Release publication is manual. Settings, credentials and private diagnostics are
not release assets. See the application README for media/cache limits and the
scope of notification preferences.
