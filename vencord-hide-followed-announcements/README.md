# HideFollowedAnnouncements

A [Vencord](https://github.com/Vendicated/Vencord) user plugin that hides
**followed-channel announcements** in every Discord server you're in.

## The problem

Many servers "follow" another server's announcement channel, so posts like
"Official Fortnite #announcements" or "Ready Or Not #announcements" get piped
into their channels. Discord has no setting to hide those, and muting the
channel also hides the server's own messages.

This plugin drops those messages before Discord shows them. Normal messages
from people are never touched: only crossposted (followed) messages are
checked.

## Settings

In **Settings → Vencord → Plugins → HideFollowedAnnouncements**:

| Setting | What it does | Default |
|---|---|---|
| Keywords | Comma-separated words. A followed announcement is hidden if its author name contains any of them. | `fortnite, ready or not` |
| Source server IDs | Comma-separated server IDs. Followed announcements from these servers are hidden whatever their name. | empty |

To get a server ID, turn on **Developer Mode** (Settings → Advanced), then
right-click the server icon → **Copy Server ID**.

## Install

User plugins aren't available in the prebuilt Vencord, so you need to build
Vencord from source once. Requires `git`, Node.js and `pnpm`.

1. Clone Vencord and install its dependencies:

   ```bash
   git clone https://github.com/Vendicated/Vencord ~/software/Vencord
   cd ~/software/Vencord
   pnpm install --frozen-lockfile
   ```

2. Copy the plugin into `src/userplugins` (the folder name doesn't matter):

   ```bash
   mkdir -p src/userplugins/hideFollowedAnnouncements
   cp /path/to/linux-stuff/vencord-hide-followed-announcements/index.ts src/userplugins/hideFollowedAnnouncements/
   ```

3. Build it and inject it into Discord (pick your Discord install when asked):

   ```bash
   pnpm build
   pnpm inject
   ```

4. Fully restart Discord, then enable **HideFollowedAnnouncements** in
   Settings → Vencord → Plugins.

## Updating

After a Discord or Vencord update (or if Vencord disappears), pull and
rebuild. Your plugin in `src/userplugins` is ignored by git, so it stays:

```bash
cd ~/software/Vencord
git pull
pnpm install --frozen-lockfile
pnpm build
pnpm inject
```

## Notes

- Hidden messages are filtered on your side only; nothing is deleted.
- If you turn the plugin off, messages that were already filtered come back
  after you reopen the channel or restart Discord.
- Vencord is licensed GPL-3.0. Client mods are against Discord's Terms of
  Service; use at your own risk.

## Links

- Vencord: <https://github.com/Vendicated/Vencord>
- Vencord docs on installing from source and user plugins:
  <https://docs.vencord.dev/installing/> and
  <https://docs.vencord.dev/installing/custom-plugins/>
