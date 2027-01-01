# Editor

Owner: frontend-dev. Milestone M18; SR-14, SR-19, IF-06, IF-08, UT-22, IT-14. Every setting of every config file, made from the files' JSON Schemas. The launcher's **All settings** section and the headset menu's last lines use the same code, so a new setting in a schema is in both without more code.

| Module | What it does |
| --- | --- |
| SettingsForm | Turns a schema and a document into a flat list of fields: a switch, a choice, a number, a text, a list or a group. Sets, adds and removes them in the document. Choosing another `shape` for a mask removes the sizes of the old shape and adds those of the new one |
| SettingsStore | Opens, checks and saves the seven files with the same schema and checks as the program that reads them. Writes the whole file at once, and not when it changed since it was opened |
| SettingsPicker | The headset menu's lines Settings of, Part, Setting and Value |

What to know:

- A file that is missing opens as the built-in one, and is made when you save. From then on a newer build's defaults for that file no longer reach you; delete the file to go back to them.
- Saving drops comments that you wrote in the file.
- A file with an error in it isn't edited; the error names the field, and you repair it in Notepad.
- `rig.json` and `mask-switches.cfg` show in the game at once. Each other file says in the window when it counts.

