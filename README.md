# Jira Tasklet

Jira Tasklet is a Windows x64 desktop client for Jira. Manage assigned and reported
issues, change statuses, post comments and keep private notes. **My plan** shows
your schedule. **Statistics** combines yearly results with a separate view of
time tracked on this PC. An optional desktop widget keeps your workday timer,
active issues and notifications in view.

Version: **0.10.26**. [Changelog](CHANGELOG.md) · [Releases](https://github.com/estkler/jira-task-manager/releases)

## Getting started

Extract the portable archive and run `Jira Tasklet.exe`. In **Settings → Jira**,
enter your server URL and a personal access token from your Jira profile.
Tasklet saves the token in Windows Credential Manager after verification.
Choose English or Russian in **Settings → General**. The app supports light
and dark themes. Closing the main window hides it in the tray. Choose **Exit**
from the tray menu to quit.

## Working with issues

Use **Incoming** for tasks assigned to you and **Outgoing** for tasks you reported.
Search, sort and filter by status in either view. Click an issue key to open Jira.
Right-click a task to copy its title or link, post a Jira comment, or edit a
private note. Notes stay on this PC. Drag a comment or note panel by its header
to detach it. The comment viewer supports images and avatars.

Use stars for favorites, pins for work you want near the top and dimming for
lower-priority issues. These marks stay local. **Settings → General** controls
which tabs and counts appear. Jira workflow transitions depend on the issue and
your permissions. Status names stay in English in both interface languages.

Click the workday timer to switch between elapsed and remaining time.
Right-click to change today's start time or workday length. In **Settings → General**,
set the default length or switch to a percentage display. This timer is independent
of the time tracked per issue.

## Issue folders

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

## Statistics

Open **Statistics** next to **My plan** in the main window.

**Summary** opens with the current year's Done and Canceled counts and shares,
monthly chart and two scrollable lists, **Applications** and **Reported by**.
Select the year heading to view previous years when earlier closing dates exist.
Total is selected first. Pick a month or status to filter both lists. Click an app
or reporter to expand its group in **Tasks** with the same period and status.
Choose **View tasks** to see all matches for the month.
Each issue counts once per distinct Jira component, so the sum of application
counts can exceed the number of tasks. Bars show shares of all matching tasks.
Choose Full year to return to the comparison. The striped current month
counts toward totals and monthly averages. Highs and lows use completed months
starting with the first known closure, including months with no tasks.
Switching between Total, Done and Canceled animates the chart and share bars
unless Windows animations are off. Counts update immediately.

### Task lists and reports

**Tasks** and **Tasklet tracking** support a Monday–Sunday week, calendar month, rolling six months,
custom dates (inclusive), and calendar year. Choose the period from the menu beside
the date range. Weekly tracking also has a day menu. Tasklet remembers the interval
and the custom dates. Each tab has its own status filter, also applied to copied reports.
Tasks opens with **Done + Canceled**. Tasklet tracking opens with **All statuses**.
Choose **Done** or **Canceled** to see one status.
Ctrl+F focuses the search field. Search by task key or name on either tab.
Tasks includes application and Jira reporter names in search, tooltips and reports.
Click an issue key to open Jira. Hover for the first retained local time entry, if available.
Choose **By application** for totals and shares of matching tasks or **By reporter**
for a breakdown ordered by Done count. Select a row to expand its tasks. Select
it again to collapse. Expanded tasks show creation and completion dates, status
and either reporter or application. **Copy report** copies the group totals regardless of expansion.
Missing names appear in a separate group. Tasklet uses Jira account identifiers when available,
falling back to the displayed name if Jira only provides that field.
Hover over a row to read the full name and creation date in a narrow window.
In Tasks → List, click a column heading to sort, then click again to reverse the
order. Missing dates stay at the end. The copied list follows the same order.
Esc clears the query first. Local tracking totals follow the search.

### How the yearly summary works

Summary shows totals for the selected calendar year starting January 1, using issues currently assigned to you.
Done and Canceled each have their own total and averages. Done + Canceled combines
the two counts before rounding. Other closed statuses are available under **All statuses**
and are counted separately in copied reports. Changing the list period, search
or status filter leaves the yearly overview unchanged.
The date comes from Jira resolutiondate or, if missing, the last verified
transition into the current closed status. Issues with no confirmed date
are flagged and excluded. Select All statuses for a current period to include ongoing and review tasks.
The monthly average includes closures through today and counts the current month as one month.
Weekly averages use complete Monday–Sunday weeks. Both include periods with zero issues.
The first year starts with the month of the first known Done or Canceled closure.
Later years start in January. The summary shows the Done monthly average and its
date range, plus the total change from the same period last year when available.
Hover over the monthly average to see the Done count for each month, their sum
and the divisor. Changing the chart filter leaves this Done average unchanged.
Hover over a month for both counts, the total and the selected measure's change
from the previous month when both months are complete.
Hover over the date or its information icon for the counting rules. Hover over
an annual total for the status breakdown, exact date ranges and averages. A dash means
there is no eligible period yet or a closing date is missing for that row.

### Local time tracking

Tasklet tracking shows only time recorded by Tasklet on this PC. Each bar and
percentage represents a share of the filtered total for the selected dates.
The view and copied report identify the local source and start date.
Tasklet estimates time while it runs with exactly one assigned In Progress
issue. Tracking pauses after five minutes without input and resumes on input.
Lock, suspend, failed sync and ambiguous status also stop tracking.
Changes made in Jira take effect on refresh. Daily totals are independent of
the workday timer and are kept per account using Windows DPAPI for 106 weeks.
Tasklet never sends time records to Jira.

## Notifications

**Settings → Notifications** lists 13 events. Choose **Feed** for each event
you want to receive, **Pop-up** for a Windows alert and **Sound** for a tone
when the alert appears. Clearing Feed disables that event. Clearing Pop-up
leaves only the feed. Turn off **Jira notification sound** to silence every event
without changing the feed, pop-ups or individual Sound choices. Turn it back
on to restore those sounds. **Preview sound** plays a sample.

New tasks, new comments, status changes and assignee changes have separate rows.
The feed includes changes to due dates, descriptions, attachments, titles,
planned dates, priorities, applications (Components), reporters and labels
when Jira returns these edits in the changelog between two refreshes.
Your own edits to these fields appear as read in history. A blue dot beside
the issue key marks unread field edits in the feed. A disabled event is not
added to history. Existing history is preserved.

Tasklet sends Windows notifications for events with a pop-up even when the
main window has focus, with or without the desktop widget.
Jira alerts use a short, soft sound when Windows reports a notification is
shown. Preview or disable it in Settings → Notifications. Several events in
one refresh share a single alert. App update announcements remain silent.
When a changed issue is still assigned to you, Tasklet can recover a transfer
and return between refreshes from the available Jira changelog. Missing or
restricted history can leave intermediate changes unreported. The footer
shows the last successful refresh time on failure when available.

### Desktop widget

Enable **Settings → General → Show desktop notification widget**. The widget can
stay visible while the main window is open.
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
pending alerts, the bell also opens history. Viewing history preserves unread notifications.

## My plan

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

## Jira refresh and status changes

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

Jira polling uses a paginated revision index with changed-detail batches,
serialized requests and rate-limit cooldown. A DPAPI-encrypted snapshot cache
reduces detail loading after restarts; interface changes do not trigger Jira reads.
Automatic refresh pauses on Windows lock/sleep by default. Token fragments and
local token labels are not displayed; credentials stay in Windows Credential Manager.

## Application updates

The app checks stable releases in this repository shortly after startup and then
at the interval selected in Settings → Jira (15–45 minutes, default 30).
It defers while the computer is locked/asleep or Jira/account/updater work is busy.
Diagnostics record check times, outcomes and whether Windows accepted the notice.
One quiet Windows notice per newer version opens **About** when clicked.

Use **Settings → About → Check** to look for updates. When a newer version is
available, choose **Update** to review release notes and start the download.
You can cancel the download. Tasklet verifies the file before installation.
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
See the [application README](Jira%20Task%20Manager/README.md) for detailed behavior and storage information.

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
