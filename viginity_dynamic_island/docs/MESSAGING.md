# Messaging

## Capability-driven rule
Inline replies are shown only when the notification advertises a reply-capable action (`inline-reply`, `reply`, or known capability). No synthetic keyboard injection is used.

## Support matrix
| App | Inline reply | Mechanism | Fallback |
|---|---:|---|---|
| Signal | Conditional | advertised `inline-reply`/`reply` action | Open app/default action |
| Telegram Desktop | Conditional | advertised `reply` action | Open app/default action |
| Slack | Conditional | advertised `reply`/`inline-reply` | Open app/default action |
| WhatsApp Desktop/Web | No by default | no standard freedesktop reply action detected | Open app/default action |
| Discord | No by default | no standard freedesktop reply action detected | Open app/default action |

## Privacy
Message bodies are not written to logs. History stores notification records as configured; reply text is not persisted by this component.
