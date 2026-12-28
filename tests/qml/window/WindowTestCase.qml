import QtQuick
import QtTest

// What the tests of the window share: they find what the user can see, and click on it.
TestCase {
    // The item that holds the window's content in the test.
    required property Item stage

    when: windowShown

    function init() {
        failOnWarning(/.?/)
    }

    // Every item below `item` with that name that the user can see, in reading order.
    function shown(item, name) {
        const found = []
        const look = i => {
            if (!i.visible)
                return
            if (i.objectName === name)
                found.push(i)
            for (const child of i.children)
                look(child)
        }
        look(item)
        const place = i => i.mapToItem(stage, 0, 0)
        return found.sort((a, b) => place(a).y - place(b).y || place(a).x - place(b).x)
    }
    // Lists and layouts place their items on the next polish.
    function settle() {
        verify(waitForPolish(stage.Window.window))
    }
    function texts(item, name) { return shown(item, name).map(i => i.text) }
    function clickOn(view, name, text) {
        const item = shown(view, name).find(i => i.text === text)
        verify(item, "there is a " + name + " called " + text)
        mouseClick(item)
        settle()
    }
}
