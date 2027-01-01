Scripts
-------

The script editor has File and Run menus and a compact toolbar. Use Run
(Ctrl+R) to execute the current editor contents, including unsaved edits;
the script file is not rewritten, and the editor stays open. Output and
errors appear below the code. Stop interrupts the separate script process.
For an opened script, relative file paths resolve from its directory;
for an untitled script, they resolve from the application's working directory.

The native script runtime runs independently of the current GUI project.
Legacy scene-building APIs (including NodeObject, Clear, InsertScene and
getScene) are not yet available; examples that depend on them, including
the Fresnel plant-generation script, cannot yet execute successfully.


https://doc.qt.io/archives/qsa-1.2.2/language.html

https://wiki.qt.io/JavaScript

https://www.ecma-international.org/publications-and-standards/standards/ecma-262/

