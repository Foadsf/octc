function [flag, errmsg] = assert_checkerror(instr, expectedmsg, expectednb)
  flag = %t; errmsg = "";
  if type(instr) == 10 then ierr = execstr(instr, "errcatch"); else error("assert_checkerror: a text is expected"); end
  if ierr == 0 then error("assert_checkerror: No error was produced while evaluating """ + instr + """."); end
  msg = lasterror();
  if argn(2) > 1 then if expectedmsg <> [] & or(msg <> expectedmsg) then
    error("assert_checkerror: Assertion failed: expected error message = """ + expectedmsg(1) + """ while computed error message = """ + msg(1) + """.");
  end; end
  if argn(2) > 2 then if ierr <> expectednb then
    error("assert_checkerror: Assertion failed: expected error number = " + string(expectednb) + " while computed error number = " + string(ierr));
  end; end
endfunction
