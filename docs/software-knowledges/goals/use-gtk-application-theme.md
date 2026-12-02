# Use a Mothership theme in GTK applications

A Mothership user needs the high-contrast analog appearance in GTK application
windows they choose to theme.

| Criterion | Observable success | Proven by |
| --- | --- | --- |
| G-GTK-1 | GTK finds the installed theme by name and applies it to a new application process. | [F-GTK-1](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-2 | Themed controls remain legible and distinguish focus, selection, and disabled states while GTK handles input. | [F-GTK-2](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-3 | A later launch can use the user's normal GTK appearance. | [F-GTK-3](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-4 | The user can make the installed theme the default for new GTK4 application processes. | [F-GTK-4](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-5 | The Panel keeps its own appearance when GTK4 clients use the global application theme. | [F-GTK-5](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-6 | Applications that follow the system appearance receive a dark preference when Mothership Analog is applied. | [F-GTK-8](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-7 | Users can validate a pack containing both shell and GTK themes and select either appearance independently. | [F-GTK-9](../flows/use-gtk-application-theme.md#scenarios) |
| G-GTK-8 | A user can preview and switch the Mothership shell from Home while client windows stay open and GTK4 app settings stay independent. | [F-GTK-10 through F-GTK-12](../flows/use-gtk-application-theme.md#switch-the-shell-theme-from-home) |
