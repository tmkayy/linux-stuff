/*
 * HideFollowedAnnouncements — Vencord user plugin
 * Hides messages that servers have piped into their channels by "following"
 * another server's announcement channel (e.g. "Official Fortnite #announcements",
 * "Ready Or Not #announcements").
 */

import { definePluginSettings } from "@api/Settings";
import definePlugin, { OptionType } from "@utils/types";
import { FluxDispatcher } from "@webpack/common";

const IS_CROSSPOST = 1 << 1;

const settings = definePluginSettings({
    keywords: {
        type: OptionType.STRING,
        description: "Comma-separated words. A followed-announcement message is hidden if its author name (e.g. \"Official Fortnite #announcements\") contains any of them.",
        default: "fortnite, ready or not"
    },
    sourceGuildIds: {
        type: OptionType.STRING,
        description: "Optional comma-separated server IDs. Followed announcements coming from these servers are hidden regardless of name.",
        default: ""
    }
});

const splitList = (s: string) =>
    s.split(",").map(x => x.trim().toLowerCase()).filter(Boolean);

function shouldHide(msg: any): boolean {
    if (!msg?.author) return false;

    // Only touch followed-channel posts (crossposts arrive via a webhook), never normal users.
    const isFollowed = (msg.flags & IS_CROSSPOST) !== 0 || msg.webhook_id != null || msg.webhookId != null;
    if (!isFollowed) return false;

    const sourceGuild = msg.message_reference?.guild_id ?? msg.messageReference?.guild_id;
    if (sourceGuild && splitList(settings.store.sourceGuildIds).includes(sourceGuild)) return true;

    const name = String(msg.author.global_name ?? msg.author.username ?? "").toLowerCase();
    return splitList(settings.store.keywords).some(k => name.includes(k));
}

function interceptor(action: any): boolean | void {
    // Single live message: returning true drops the action entirely.
    if ((action.type === "MESSAGE_CREATE" || action.type === "MESSAGE_UPDATE") && shouldHide(action.message))
        return true;

    // Any batch of messages (channel history, Discord's local cache, mentions, ...).
    if (Array.isArray(action.messages))
        action.messages = action.messages.filter((m: any) => !shouldHide(m));
}

export default definePlugin({
    name: "HideFollowedAnnouncements",
    description: "Hides followed-channel announcements (Fortnite, Ready Or Not, or anything you add) in every server you're in.",
    authors: [{ name: "you", id: 0n }],
    settings,

    start() {
        (FluxDispatcher as any).addInterceptor(interceptor);
    },

    stop() {
        const d = FluxDispatcher as any;
        d._interceptors = d._interceptors?.filter((f: any) => f !== interceptor);
    }
});
