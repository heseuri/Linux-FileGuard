#!/bin/sh
set -eu

work=$(mktemp -d)
pid=
cleanup() {
    if [ -n "$pid" ]; then
        kill -TERM "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
    fi
    rm -rf -- "$work"
}
trap cleanup EXIT
trap 'exit 1' INT TERM

wait_for() {
    tries=0
    until "$@" 2>/dev/null; do
        tries=$((tries + 1))
        if [ "$tries" -ge 100 ] || ! kill -0 "$pid" 2>/dev/null; then
            printf 'Timed out waiting for %s\n' "$*" >&2
            cat "$work/monitor.log" >&2
            exit 1
        fi
        sleep 0.05
    done
}

mkdir "$work/watch"
printf 'abc' > "$work/watch/baseline.txt"
mkdir "$work/watch/subdir"
printf 'nested' > "$work/watch/subdir/ignored.txt"
ln -s baseline.txt "$work/watch/link"
mkfifo "$work/watch/pipe"
db="$work/events.db"
printf 'watch_path = %s\ndb_path = %s\n' "$work/watch" "$db" > "$work/settings.conf"

./fileguard -c "$work/settings.conf" watch > "$work/monitor.log" 2>&1 &
pid=$!
wait_for grep -q '^Watching ' "$work/monitor.log"
grep -Fq "$work/watch" "$work/monitor.log"

./fileguard -d "$db" files > "$work/files"
old_hash=ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad
grep -Fq "$old_hash" "$work/files"
[ "$(wc -l < "$work/files")" -eq 2 ]
./fileguard -d "$db" logs > "$work/events"
[ "$(wc -l < "$work/events")" -eq 1 ]

if ./fileguard -d "$db" watch "$work/watch" > "$work/second.log" 2>&1; then
    echo 'Duplicate monitor unexpectedly started' >&2
    exit 1
fi
grep -Fq 'Lock watch directory' "$work/second.log"

touch "$work/watch/new.txt"
wait_for grep -Fq '[LOW] CREATED new.txt' "$work/monitor.log"
printf 'changed' > "$work/watch/baseline.txt"
wait_for grep -Fq '[MEDIUM] MODIFIED baseline.txt' "$work/monitor.log"
printf 'changed' > "$work/watch/baseline.txt"
mv "$work/watch/new.txt" "$work/watch/renamed.txt"
wait_for grep -Fq '[LOW] CREATED renamed.txt' "$work/monitor.log"
rm "$work/watch/baseline.txt"
wait_for grep -Fq '[HIGH] DELETED baseline.txt' "$work/monitor.log"

kill -INT "$pid"
wait "$pid"
pid=
grep -Fq 'Monitoring stopped' "$work/monitor.log"
./fileguard -d "$db" logs > "$work/events"
new_hash=$(printf 'changed' | sha256sum | cut -d ' ' -f 1)
awk -F '\t' -v old="$old_hash" -v new="$new_hash" '
    $2 == "LOW" && $3 == "CREATED" && $5 == "new.txt" && $6 == "-" { created++ }
    $2 == "MEDIUM" && $3 == "MODIFIED" && $5 == "baseline.txt" &&
        $6 == old && $7 == new { modified++ }
    $2 == "HIGH" && $3 == "DELETED" && $5 == "baseline.txt" &&
        $6 == new && $7 == "-" { deleted++ }
    $2 == "HIGH" && $3 == "DELETED" && $5 == "new.txt" { moved_out++ }
    $2 == "LOW" && $3 == "CREATED" && $5 == "renamed.txt" { moved_in++ }
    END {
        if (NR != 6 || created != 1 || modified != 1 || deleted != 1 ||
            moved_out != 1 || moved_in != 1) exit 1
    }
' "$work/events"
./fileguard -d "$db" files > "$work/files"
[ "$(wc -l < "$work/files")" -eq 2 ]
grep -Fq 'renamed.txt' "$work/files"

if ./fileguard -d "$work/watch/inside.db" watch "$work/watch" > "$work/inside.log" 2>&1; then
    echo 'Database inside the watched directory was accepted' >&2
    exit 1
fi
[ ! -e "$work/watch/inside.db" ]
grep -Fq "Place the database outside the watched directory" "$work/inside.log"

# A restart refreshes the snapshot while preserving previous events.
printf 'offline' > "$work/watch/offline.txt"
./fileguard -d "$db" watch "$work/watch" > "$work/restart.log" 2>&1 &
pid=$!
wait_for grep -q '^Watching ' "$work/restart.log"
kill -TERM "$pid"
wait "$pid"
pid=
grep -Fq 'Monitoring stopped' "$work/restart.log"
./fileguard -d "$db" files | grep -Fq 'offline.txt'
./fileguard -d "$db" logs > "$work/restarted_events"
cmp "$work/events" "$work/restarted_events"
mkdir "$work/empty"
./fileguard -d "$db" watch "$work/empty" > "$work/removed.log" 2>&1 &
pid=$!
wait_for grep -q '^Watching ' "$work/removed.log"
rmdir "$work/empty"
tries=0
while kill -0 "$pid" 2>/dev/null; do
    tries=$((tries + 1))
    if [ "$tries" -ge 100 ]; then
        echo 'Monitor stayed active after the watched directory was removed' >&2
        exit 1
    fi
    sleep 0.05
done
if wait "$pid"; then
    pid=
    echo 'Monitor reported success after the watched directory was removed' >&2
    exit 1
fi
pid=
grep -Fq '[HIGH] Watched directory is no longer available' "$work/removed.log"

echo 'FileGuard scenario passed.'
