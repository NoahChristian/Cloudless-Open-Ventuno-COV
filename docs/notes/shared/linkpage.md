<!--
SPDX-License-Identifier: MIT
Copyright (c) 2026 Noah Christian
-->

# linkpage: the `page` verb

`shared/linkpage.h`. The microcontroller unit (MCU) renders a Hypertext
Markup Language (HTML) template with its own live values and the Linux
processor reads the result out over the link; `python/cov/pageproxy.py` serves
it over HTTP. The wire format is in
[`docs/PROTOCOL.md`](../../PROTOCOL.md), "Pages".

## The template

Server-side includes, as Apache's `mod_include` spells them, cut down to one
directive, with `var` as its only attribute:

    <!--#echo var="NAME" -->

NAME is 1 to 32 of `[A-Za-z0-9_]`, and spaces around the parts are free.
The value comes from the application's lookup and is escaped for HTML
(`& < > " '`), so a value can never become markup. Everything else in the
template is copied unchanged, ordinary `<!-- comments -->` included.

What does not render cleanly stays visible in the page, so a reader sees
it without a log:

| In the template | In the page | Counted as |
|---|---|---|
| a NAME the lookup does not know | `(none)`, Apache's default for an unset variable | `unknown_vars` |
| any other directive, or an `echo` with anything else in it | `[an error occurred while processing this directive]`, Apache's own text | `bad_directives` |
| `<!--#` never closed by `-->` | the text as written | |

## Why a snapshot and a render number

A rendered page is larger than one frame (`LINKP_CHUNK_MAX`, 1000 bytes of
page per reply), so it is read in pieces. Rendering each piece on request
would join pieces of different moments: an uptime from one render beside
counters from the next, or a value whose length changed shifting every
offset after it.

So render number 0 renders the whole page into the snapshot buffer and
returns the first piece with the number that render was given. Every later
piece names that number. When another request has rendered since, the
number no longer matches and the piece is refused; the reader asks again
from 0. The number skips 0 when it wraps, because 0 means "render now".

A chunk request is also refused when it names another page than the one in
the snapshot, even with the current number: the number alone would let a
reader of one page receive bytes of another.

## Refusals

Each carries a reason string, as every verb refusal does.

| Status | When | `python/cov/pageproxy.py` serves |
|---|---|---|
| `LINKV_S_BAD_ARGS` "no such page" | the name is valid and not in the table | 404 |
| `LINKV_S_BAD_ARGS`, other reasons | arguments too short, a bad name, render 0 with an offset, an offset past the end | 502 |
| `LINKV_S_FAILED` "stale render" | the render or page named is not the current one | asks again, up to 3 times; then 503 |
| `LINKV_S_TOO_BIG` | the page does not fit the snapshot buffer | 500 |

A render that does not fit has already overwritten the snapshot, so it
also clears the current number: no earlier render can be read after it.

## Who may ask

`page` is an open verb on the Ventuno Q's own image: its pages show what
`whoami` and the link's own counters already disclose. A page that showed
anything else would need its own row with `LINKV_AUTH`.
