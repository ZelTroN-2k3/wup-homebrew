/* httpd: embedded HTTP web server (TCP port 80) for the Homebrew Menu.
 * Open http://<GamePad-IP> from any PC or smartphone browser to inspect GamePad status,
 * drag & drop install .wup apps, and browse/download/upload/delete files on littlefs. */
#pragma once

int  httpd_open(void);          /* listen on TCP 80; 0 = ok */
void httpd_close(void);         /* stop server and close active connections */
void httpd_step(void);          /* drive pending requests (called from menu_poll) */
int  httpd_busy(void);          /* nonzero while a request/transfer is in flight */
int  httpd_apps_changed(void);  /* 1 once after /apps changed (consumed on read) */
