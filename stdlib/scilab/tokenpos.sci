function kdf = tokenpos(s, sep)
  // first and last positions of the tokens of s
  if argn(2) < 2 then sep = [" ", ascii(9)]; end
  kdf = []; a = 0;
  for i = 1:length(s)
    if or(part(s, i) == sep) then
      if a then kdf = [kdf; a, i - 1]; a = 0; end
    elseif a == 0 then
      a = i;
    end
  end
  if a then kdf = [kdf; a, length(s)]; end
endfunction
