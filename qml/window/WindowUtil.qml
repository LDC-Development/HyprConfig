pragma Singleton

import QtQuick
import HyprConfig.Core

// Helpers shared by the parts of the window. They read only their arguments, so they are safe in
// bindings.
QtObject {
    // What the user typed in a field is a change once the focus leaves the field. This makes it one
    // now, and the user stays in the field. `place` has the focus for a moment.
    function takeWhatIsTyped(place: Item) {
        const field = place.Window.activeFocusItem
        place.forceActiveFocus()
        if (field)
            field.forceActiveFocus()
    }

    // How long a list of the bridge is: it may be a sequence, not a JavaScript array.
    function count(list: var): int {
        return list.length
    }

    // How many unsaved changes a program has. An option counts once for each scope with one, as the
    // review page lists them.
    function changeCount(target: Target): int {
        let count = 0
        for (const option of target.modifiedOptions)
            count += option.modifiedScopes.length
        return count
    }

    // What a scope of the bridge is called on the screen.
    function scopeText(scope: string): string {
        return scope.length > 0 ? scope : qsTr("All monitors")
    }

    // Where the user finds an option: its page and section.
    function placeOf(option: Option): string {
        return [option.page.title, option.section.title].filter(t => t.length > 0).join(" › ")
    }
}
