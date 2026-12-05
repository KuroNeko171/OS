
#!/bin/sh

set -u

SHARED_DIR=${SHARED_DIR:-/shared}
LOCK_FILE="$SHARED_DIR/.lock"


CONTAINER_ID=$(cat /proc/sys/kernel/random/uuid)

counter=1


exec 9>>"$LOCK_FILE"

echo "Container ID: $CONTAINER_ID"

while :
do
    # Эксклюзивная блокировка
    flock -x 9

    number=1

    while :
    do
        filename=$(printf "%03d" "$number")
        filepath="$SHARED_DIR/$filename"

        if [ -e "$filepath" ] || [ -L "$filepath" ]; then
            number=$((number + 1))
            continue
        fi

        if (set -C; printf '%s\n%s\n' "$CONTAINER_ID" "$counter" > "$filepath") 2>/dev/null
        then
            break
        fi

        number=$((number + 1))
    done

    # Освобождаем блокировку
    flock -u 9

    echo "Created: $filename, counter: $counter"


    sleep 1


    rm -f -- "$filepath"

    echo "Deleted: $filename"

    counter=$((counter + 1))

    sleep 1

done
