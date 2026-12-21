function fprintfMat(file, M, fmt, txt)
  if argn(2) < 3 then fmt = "%f"; end
  fd = mopen(file, "wt");
  if argn(2) > 3 then for i = 1:size(txt, "*"), mfprintf(fd, "%s\n", txt(i)); end; end
  for i = 1:size(M, 1)
    r = "";
    for j = 1:size(M, 2)
      if j > 1 then r = r + " "; end
      r = r + msprintf(fmt, M(i, j));
    end
    mfprintf(fd, "%s\n", r);
  end
  mclose(fd);
endfunction
