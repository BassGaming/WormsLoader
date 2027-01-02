// The modes draw from their own files: the OpenGL functions loaded in one file must be there in all of them.
#include "../art.h"
bool art_ready_in_other_file() { return glUseProgram && glUniform4f; }
