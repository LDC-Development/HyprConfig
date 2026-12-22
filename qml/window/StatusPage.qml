import HyprConfig.Core

// Shown in the tab of a program that has no options to show: the core is still looking, or
// something is wrong. What is wrong comes from the core; this page adds what to do about it.
MessagePage {
    id: statusPage

    required property string title // of the program
    required property int status   // Target.Status
    required property list<issue> problems

    function has(code: int): bool {
        return problems.some(p => p.code === code)
    }

    working: status === Target.Detecting || status === Target.Loading
    heading: {
        switch (status) {
        case Target.Detecting:
            return qsTr("Looking for %1…").arg(title)
        case Target.Loading:
            return qsTr("Loading the options of %1…").arg(title)
        case Target.Failed:
            // An invalid schema is a mistake in HyprConfig, not in the user's files.
            return has(Issue.SchemaInvalid) ? qsTr("%1 can't be configured").arg(title)
                                            : qsTr("The settings of %1 can't be read").arg(title)
        default:
            return qsTr("%1 can't be configured").arg(title)
        }
    }
    lines: {
        const lines = problems.map(p => p.message)
        if (has(Issue.TooOld))
            lines.push(qsTr("Update %1, then open HyprConfig again.").arg(title))
        else if (status === Target.Failed && has(Issue.SchemaInvalid))
            lines.push(qsTr("This is a mistake in HyprConfig. Your files were not changed."))
        else if (status === Target.Failed)
            lines.push(qsTr("HyprConfig won't change anything until it can read the file again. Once the file is fixed, the options come back by themselves."))
        return lines
    }
}
