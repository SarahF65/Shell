/*
 * CS252: Systems Programming
 * Purdue University
 * Example that shows how to read one line with simple editing
 * using raw terminal.
 */

#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

#define MAX_BUFFER_LINE 2048

extern void tty_raw_mode(void);

// Buffer where line is stored
int line_length;
char line_buffer[MAX_BUFFER_LINE];

// Cursor position
int cursor = 0;

// Dynamic history
#define MAX_HISTORY 100

char *history[MAX_HISTORY];
int history_length = 0;
int history_index = -1;

// Simple history array
// This history does not change. 
// Yours have to be updated.
// int history_index = 0;
// char * history [] = {
//   "ls -al | grep x", 
//   "ps -e",
//   "cat read-line-example.c",
//   "vi hello.c",
//   "make",
//   "ls -al | grep xxx | grep yyy"
// };
// int history_length = sizeof(history)/sizeof(char *);

static char *strdup_local(const char *s) {
  if (s == NULL) {
    return NULL;
  }

  size_t len = strlen(s);
  char *copy = malloc(len + 1);
  if (!copy) {
    perror("malloc failed");
    exit(1);
  }

  strcpy(copy, s);
  return copy;
}

void read_line_print_usage()
{
  char * usage = "\n"
    " ctrl-?       Print usage\n"
    " Backspace    Deletes last character\n"
    " up arrow     See last command in the history\n"
    " left/right   Move cursor\n"
    " home(ctrl-A) Move to beginning\n"
    " end(ctrl-E)  Move to end\n";

  write(1, usage, strlen(usage));
}

/* 
 * Input a line with some basic editing.
 */
char * read_line() {

  // Set terminal in raw mode
  tty_raw_mode();

  line_length = 0;
  cursor = 0;

  // Read one line until enter is typed
  while (1) {

    // Read one character in raw mode.
    char ch;
    read(0, &ch, 1);

    if (ch>=32) {       // It is a printable character. 

      // Do echo
      // write(1,&ch,1);

      // Shift characters right from cursor
      if (line_length < MAX_BUFFER_LINE-2) {
        for (int i = line_length; i > cursor; i--) {
          line_buffer[i] = line_buffer[i-1];
        }
        line_buffer[cursor] = ch;
        line_length++;

        // write from cursor to end
        write(1, &line_buffer[cursor], line_length - cursor);

        // move cursor back to correct position
        for (int i = cursor+1; i < line_length; i++) {
          write(1, "\b", 1);
        }
        cursor++;
      }
    }
    else if (ch==10) {      // <Enter> was typed. Return line
      // Print newline
      write(1,&ch,1);

      break;
    }
    else if (ch == 31) {     // ctrl-?
      read_line_print_usage();
      line_buffer[0] = '\0';
      line_length = 0;
      cursor = 0;
      break;
    }
    else if (ch == 8) {       // <backspace> was typed. Remove previous character read.
      if (cursor > 0) {
        for (int i = cursor-1; i < line_length-1; i++) {
          line_buffer[i] = line_buffer[i+1];
        }
        line_length--;
        cursor--;
        line_buffer[line_length] = '\0';

        // redraw from cursor
        write(1, "\b", 1);
        if (line_length - cursor > 0) {
          write(1, &line_buffer[cursor], line_length - cursor);
        }
        write(1, " ", 1);
        for (int i = cursor; i <= line_length; i++) {
          write(1, "\b", 1);
        }
      }
    }
    else if (ch == 4) { // Ctrl-D, delete at cursor
      if (cursor < line_length) {
          // shift characters left
          for (int i = cursor; i < line_length - 1; i++) {
              line_buffer[i] = line_buffer[i + 1];
          }
          line_length--;
          line_buffer[line_length] = '\0';

          // redraw from cursor
          write(1, &line_buffer[cursor], line_length - cursor);

          // clear the last character left on screen
          write(1, " ", 1);

          // move cursor back to original position
          for (int i = cursor; i <= line_length; i++) {
              write(1, "\b", 1);
          }
        }
      }

    else if (ch == 1) {       // Ctrl-A, home: cursor to beginning of line
      while (cursor > 0) {
        write(1, "\b", 1);
        cursor--;
      }
    }
    else if (ch == 5) {       // Ctrl-E, cursor to end of line
      while (cursor < line_length) {
        write(1, &line_buffer[cursor], 1);
        cursor++;
      }
    }
    else if (ch==27) {        // Escape sequence. Read two chars more
      // HINT: Use the program "keyboard-example" to
      // see the ascii code for the different chars typed.
      //
      char ch1; 
      char ch2;
      read(0, &ch1, 1);
      read(0, &ch2, 1);
      if (ch1==91 && ch2==65) {     // Up arrow. Print next line in history.
        // Erase old line
        // Print backspaces
        int i = 0;
        for (i =0; i < line_length; i++) {
          ch = 8;
          write(1,&ch,1);
        }

        // Print spaces on top
        for (i =0; i < line_length; i++) {
          ch = ' ';
          write(1,&ch,1);
        }

        // Print backspaces
        for (i =0; i < line_length; i++) {
          ch = 8;
          write(1,&ch,1);
        }	

        // Copy line from history
        if (history_length > 0) {
          if (history_index < 0) {
            history_index = history_length - 1;
          }
          strcpy(line_buffer, history[history_index]);
          line_length = strlen(line_buffer);
          history_index = (history_index + 1) % history_length;

          // echo line
          write(1, line_buffer, line_length);
        }
      } else if (ch1==91 && ch2==66) {        // Down arrow
        int i;
        for (i = 0; i < line_length; i++) {
          write(1, "\b", 1);
        }
        for (i = 0; i < line_length; i++) {
          write(1, " ", 1);
        }
        for (i = 0; i < line_length; i++) {
          write(1, "\b", 1);
        }

        // Show next command in history
        if (history_length > 0) {
          if (history_index > 0) {
            history_index--;
          } else {
            history_index = 0;
          }

          // if at newest entry, clear line
          if (history_index == 0) {
            line_buffer[0] = '\0';
            line_length = 0;
          } else {
            strcpy(line_buffer, history[history_index]);
            line_length = strlen(line_buffer);
          }

          // echo new line
          write(1, line_buffer, line_length);
          cursor = line_length;
        }

      } else if (ch1==91 && ch2==67) {        // Right arrow
        // fprintf(stderr, "[DEBUG] Right arrow pressed\n");
        if (cursor < line_length) {
          write(1, &line_buffer[cursor], 1);
          cursor++;
        }
      } else if (ch1==91 && ch2==68) {        // Left arrow
        // fprintf(stderr, "[DEBUG] Left arrow pressed\n");
        if (cursor > 0) {
          write(1, "\b", 1);
          cursor--;
        }
      }

    }

  }

  // Add eol and null char at the end of string
  // line_buffer[line_length]=10;
  // line_length++;
  // line_buffer[line_length] = '\0';

  // Store current line in buffer without newline for history
  // line_length++;
  line_buffer[line_length] = '\0';
  
  // Add to history (without newline)
  if (line_length > 0) {
    if (history_length < MAX_HISTORY) {
      history[history_length] = strdup_local(line_buffer);
      history_length++;
    } else {
      free(history[0]);
      for (int i = 1; i < MAX_HISTORY; i++) {
        history[i-1] = history[i];
      }
      history[MAX_HISTORY-1] = strdup_local(line_buffer);
    }
    // fprintf(stderr, "in history: %s\n", history[history_length-1]);
  }

  // Now add newline and null terminator for command execution
  line_buffer[line_length] = '\n';
  line_length++;
  line_buffer[line_length] = '\0';

  return line_buffer;
}

