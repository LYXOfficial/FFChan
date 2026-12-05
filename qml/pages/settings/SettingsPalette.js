// Shared semantic colours for the settings page. The theme only exposes accent
// and ink tokens, so status colours live here instead of as literal hex values
// scattered across the cards.
.pragma library

function success(dark) {
    return dark ? "#4ECB8D" : "#1E9E63"
}

function danger(dark) {
    return dark ? "#F27E7E" : "#D24545"
}
