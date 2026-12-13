#!/usr/bin/env python3
"""Live sort-support probe for the empty-query browse (card t_e6a4c12c).

Re-runnable evidence tool for the v2.1.0 global-sort card. Anonymous; pure
stdlib; ~20 requests with 1s pacing. Run from anywhere:

    python3 tools/probe_sort_support.py

Method: for each site, fetch the baseline empty-query browse and variants
carrying sort/orderby parameters, then compare FULL result-id sequences
(not just prefixes). A parameter that changes the order is honored; an
identical sequence means the parameter is ignored (or the order matches the
default). Positive controls prove the methodology detects sort where sort
exists, so null results are meaningful rather than a broken probe.

Findings recorded 2026-12-13 06:05-06:20 UTC (full transcript on-card):

nhentai v2 API (OpenAPI spec https://nhentai.net/api/v2/openapi.json):
  * /api/v2/galleries (the app's empty-query browse) documents ONLY
    page+per_page. Live: sort=date, sort=popular, sort=popular-week,
    sort=bogus_value and sort= (empty) all returned the IDENTICAL 25-id
    sequence. Sort is NOT supported on the browse.
  * /api/v2/search documents the sort enum
    (date|popular|popular-today|popular-week|popular-month) and honors it
    (positive control: query=yuri reorders under sort=popular and
    sort=popular-month). It rejects an empty query (HTTP 400, "String
    should have at least 1 character"), so it cannot carry the browse.
  * /api/v2/galleries/tagged documents the same enum (+pending family) and
    honors it live (sort=popular reorders tag 29917). The app's TAG mode
    already appends &sort=popular here.
  * /api/v2/galleries/popular is a bare array, a fixed 5-item feed that
    ignores page params: not a paginated sorted browse.

e-hentai:
  * /lofi/ (the app's browse): orderby=2..5, sort=2 and
    f_search=&orderby=2 all returned the IDENTICAL 25-gid sequence; the
    HTML carries no sort UI. Sort is NOT supported.
  * The anonymous main site (https://e-hentai.org/?page=1) has only the
    f_cats/f_search inputs and ignores orderby: no anonymous sort surface.
  * api.e-hentai.org/api.php is POST-only (GET: "Empty JSON Request") and
    rejects globaledsearch outright ("Unsupported method provided").

Verdict: neither site's empty-query browse honors sort, so the app's
ALL-mode sort toggle stays blocked (searchpath::sortToggleFor builds the
honest per-site dialog) and no client-side fake sort is applied over
paginated results. Sort remains where the APIs honor it: nhentai search
and tagged listings (wired by searchpath::nhentaiListingUrl).
"""

import json
import re
import time
import urllib.error
import urllib.request

UA = "ComicNX-sort-probe (anonymous listing probe)"


def get(url, timeout=40):
    req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "*/*"})
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode("utf-8", "replace")
    except Exception as e:  # transport failure
        return 0, str(e)


def post(url, payload, timeout=40):
    data = json.dumps(payload).encode()
    req = urllib.request.Request(
        url, data=data, headers={"User-Agent": UA, "Content-Type": "application/json"}
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as r:
            return r.status, r.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as e:
        return e.code, e.read().decode("utf-8", "replace")
    except Exception as e:
        return 0, str(e)


def nh_ids(url):
    """Return (status, [ids], note) for an nhentai v2 listing URL."""
    st, body = get(url)
    if st != 200:
        return st, None, body[:160]
    try:
        d = json.loads(body)
    except Exception as e:
        return st, None, "parse: %s" % e
    res = d.get("result") if isinstance(d, dict) else (d if isinstance(d, list) else None)
    if not isinstance(res, list):
        return st, None, "keys=%s" % (list(d.keys()) if isinstance(d, dict) else "?")
    return st, [str(x.get("id")) for x in res if isinstance(x, dict)], ""


def eh_gids(url):
    """Return (status, [gids], note) for an e-hentai HTML surface URL."""
    st, body = get(url)
    if st != 200:
        return st, None, body[:160]
    found = re.findall(r"/(?:lofi/)?g/(\d+)/", body)
    seen, out = set(), []
    for g in found:
        if g not in seen:
            seen.add(g)
            out.append(g)
    return st, out, ""


def compare(label, ids, baseline):
    if ids is None:
        print("  %-34s no ids" % label)
        return
    if baseline is None:
        return
    if ids == baseline:
        verdict = "IDENTICAL to baseline (param ignored or same order)"
    else:
        match = sum(1 for x, y in zip(ids, baseline) if x == y)
        verdict = "DIFFERENT from baseline (%d/%d positions match)" % (
            match,
            min(len(ids), len(baseline)),
        )
    print("  -> %-34s %s" % (label, verdict))


def probe_nhentai():
    print("=" * 72)
    print("PART 1: nhentai v2 /api/v2/galleries (empty-query browse)")
    print("=" * 72)
    base_url = "https://nhentai.net/api/v2/galleries?page=1&per_page=25"
    variants = [
        ("baseline (no sort param)", base_url),
        ("sort=date", base_url + "&sort=date"),
        ("sort=popular", base_url + "&sort=popular"),
        ("sort=popular-week", base_url + "&sort=popular-week"),
        ("sort=bogus_value", base_url + "&sort=bogus_value"),
        ("sort (empty value)", base_url + "&sort="),
    ]
    results = {}
    baseline = None
    for label, url in variants:
        time.sleep(1.0)
        st, ids, err = nh_ids(url)
        results[label] = (st, ids, err)
        if baseline is None:
            baseline = ids
        head = ids[:3] if ids else "-"
        print("%-28s HTTP %s n=%s first3=%s %s" % (label, st, len(ids) if ids else "-", head, err))
    for label in list(results)[1:]:
        compare(label, results[label][1], baseline)

    print()
    print("PART 1b: nhentai v2 OpenAPI spec (documented params)")
    st, body = get("https://nhentai.net/api/v2/openapi.json")
    print("GET /api/v2/openapi.json -> HTTP %s, %d bytes" % (st, len(body)))
    if st == 200:
        try:
            spec = json.loads(body)
            for path in sorted(spec.get("paths", {})):
                if "galler" not in path and "search" not in path:
                    continue
                for method, op in spec["paths"][path].items():
                    if not isinstance(op, dict):
                        continue
                    params = [
                        (q.get("name"), (q.get("schema") or {}).get("enum") or (q.get("schema") or {}).get("type"))
                        for q in op.get("parameters", [])
                    ]
                    print("  %s %s -> params %s" % (path, method, params))
        except Exception as e:
            print("  spec parse error: %s" % e)

    print()
    print("=" * 72)
    print("PART 2: POSITIVE CONTROL - nhentai /search sort behavior")
    print("=" * 72)
    sbase = "https://nhentai.net/api/v2/search?query=yuri&page=1"
    sres = {}
    for label, url in [
        ("search yuri (no sort)", sbase),
        ("search yuri sort=date", sbase + "&sort=date"),
        ("search yuri sort=popular", sbase + "&sort=popular"),
        ("search yuri sort=popular-month", sbase + "&sort=popular-month"),
    ]:
        time.sleep(1.0)
        st, ids, err = nh_ids(url)
        sres[label] = ids
        print("%-32s HTTP %s n=%s first4=%s %s" % (label, st, len(ids) if ids else "-", ids[:4] if ids else "-", err))
    compare("sort=date", sres["search yuri sort=date"], sres["search yuri (no sort)"])
    compare("sort=popular", sres["search yuri sort=popular"], sres["search yuri (no sort)"])
    compare("sort=popular-month", sres["search yuri sort=popular-month"], sres["search yuri (no sort)"])

    print()
    print("PART 2b: empty-query /search (would it carry the browse?)")
    for label, url in [
        ("search query= (empty)", "https://nhentai.net/api/v2/search?query=&page=1"),
        ("search no query param", "https://nhentai.net/api/v2/search?page=1"),
    ]:
        time.sleep(1.0)
        st, ids, err = nh_ids(url)
        print("%-32s HTTP %s %s" % (label, st, err if err else "n=%s" % (len(ids) if ids else "-")))

    print()
    print("=" * 72)
    print("PART 3: nhentai /galleries/tagged live sort check (TAG mode path)")
    print("=" * 72)
    tbase = "https://nhentai.net/api/v2/galleries/tagged?tag_id=29917&page=1&per_page=25"
    tres = {}
    for label, url in [
        ("tagged 29917 no sort", tbase),
        ("tagged 29917 sort=date", tbase + "&sort=date"),
        ("tagged 29917 sort=popular", tbase + "&sort=popular"),
    ]:
        time.sleep(1.0)
        st, ids, err = nh_ids(url)
        tres[label] = ids
        print("%-32s HTTP %s n=%s first4=%s %s" % (label, st, len(ids) if ids else "-", ids[:4] if ids else "-", err))
    compare("sort=date", tres["tagged 29917 sort=date"], tres["tagged 29917 no sort"])
    compare("sort=popular", tres["tagged 29917 sort=popular"], tres["tagged 29917 no sort"])

    print()
    print("PART 3b: /galleries/popular shape (bare-array note)")
    for url in [
        "https://nhentai.net/api/v2/galleries/popular?page=1",
        "https://nhentai.net/api/v2/galleries/popular?page=2",
    ]:
        time.sleep(1.0)
        st, body = get(url)
        note = ""
        try:
            d = json.loads(body)
            note = "items=%d first=%s" % (
                len(d) if isinstance(d, list) else -1,
                [str(x.get("id")) for x in d[:3]] if isinstance(d, list) else "?",
            )
        except Exception:
            note = body[:100]
        print("  %-58s HTTP %s %s" % (url.split("/popular")[1], st, note))


def probe_ehentai():
    print()
    print("=" * 72)
    print("PART 4: e-hentai lo-fi /lofi/ (empty-query browse)")
    print("=" * 72)
    variants = [
        ("baseline (no params)", "https://e-hentai.org/lofi/"),
        ("orderby=2", "https://e-hentai.org/lofi/?orderby=2"),
        ("orderby=3", "https://e-hentai.org/lofi/?orderby=3"),
        ("orderby=4", "https://e-hentai.org/lofi/?orderby=4"),
        ("orderby=5", "https://e-hentai.org/lofi/?orderby=5"),
        ("sort=2", "https://e-hentai.org/lofi/?sort=2"),
        ("f_search=&orderby=2", "https://e-hentai.org/lofi/?f_search=&orderby=2"),
    ]
    results = {}
    baseline = None
    for label, url in variants:
        time.sleep(1.2)
        st, gids, err = eh_gids(url)
        results[label] = (st, gids, err)
        if baseline is None:
            baseline = gids
        print("%-24s HTTP %s n=%s first3=%s %s" % (label, st, len(gids) if gids else "-", gids[:3] if gids else "-", err[:80] if err else ""))
    for label in list(results)[1:]:
        compare(label, results[label][1], baseline)

    print()
    print("PART 4b: lo-fi HTML surface scan for sort controls")
    st, body = get("https://e-hentai.org/lofi/")
    if st == 200:
        low = body.lower()
        for token in ["sort", "orderby", "order by", "newest", "oldest", "popular"]:
            hits = [m.start() for m in re.finditer(token, low)][:2]
            if not hits:
                print("  %-10s absent" % token)
            for i in hits:
                print("  found %r ...%s..." % (token, re.sub(r"\s+", " ", body[max(0, i - 50):i + 70])))
    else:
        print("  baseline GET failed HTTP %s" % st)

    print()
    print("=" * 72)
    print("PART 5: e-hentai MAIN site (context) + official API (for the record)")
    print("=" * 72)
    mb = None
    for label, url in [
        ("main baseline", "https://e-hentai.org/?page=1"),
        ("main orderby=2", "https://e-hentai.org/?page=1&orderby=2"),
        ("main orderby=3", "https://e-hentai.org/?page=1&orderby=3"),
    ]:
        time.sleep(1.2)
        st, body = get(url)
        gids = None
        if st == 200:
            found = re.findall(r"/g/(\d+)/", body)
            seen, gids = set(), []
            for g in found:
                if g not in seen:
                    seen.add(g)
                    gids.append(g)
        if mb is None:
            mb = gids
            print("%-18s HTTP %s n=%s first3=%s" % (label, st, len(gids) if gids else "-", gids[:3] if gids else "-"))
            if st == 200:
                inputs = sorted(set(re.findall(r"<input[^>]*name=\"([^\"]*)\"", body)))
                print("  form input names: %s" % inputs[:20])
        else:
            compare(label, gids, mb)

    api = "https://api.e-hentai.org/api.php"
    for label, payload in [
        ("globaledsearch empty q", {"method": "globaledsearch", "user_agent": UA, "parameters": {"q": "", "page": 1}}),
        ("globaledsearch +sort=2", {"method": "globaledsearch", "user_agent": UA, "parameters": {"q": "", "page": 1, "sort": 2}}),
    ]:
        time.sleep(1.2)
        st, body = post(api, payload)
        print("POST %-24s HTTP %s head=%s" % (label, st, body[:120].replace("\n", " ")))
    st, body = get(api)
    print("GET  api.php                  HTTP %s head=%s" % (st, body[:100].replace("\n", " ")))


if __name__ == "__main__":
    probe_nhentai()
    probe_ehentai()
    print()
    print("done")