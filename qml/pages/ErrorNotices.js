.pragma library

var recent = {}
var repeatInterval = 5000

// Several pages can bind the same client error; publish each message once per interval.
function claim(message, now) {
    for (var key in recent) {
        if (now - recent[key] >= repeatInterval)
            delete recent[key]
    }
    if (recent.hasOwnProperty(message))
        return false
    recent[message] = now
    return true
}
