function r = strjust (s, pos)
  % move the text of each row to the "left", "center" or (default) "right"
  if (nargin < 1)
    error ("Octave:invalid-fun-call", ["Invalid call to strjust.  Correct usage is:\n\n" ...
           " -- STR = strjust (S)\n -- STR = strjust (S, POS)"]);
  end
  if (! ischar (s) || ndims (s) > 2)
    error ("strjust: S must be a string or 2-D character matrix");
  end
  if (isempty (s))
    r = s;
    return;
  end
  if (nargin < 2 || any (strcmpi (pos, "right")))
    part = 1;
  elseif (any (strcmpi (pos, "left")))
    part = 0;
  else
    part = 0.5;
  end
  [nr, nc] = size (s);
  r = repmat (' ', nr, nc);
  text = s != " " & s != "\0";
  for i = 1:nr
    k = find (text(i,:));
    if (! isempty (k))
      n = k(end) - k(1) + 1;
      at = floor ((nc - n) * part);
      r(i, at+1:at+n) = s(i, k(1):k(end));
    end
  end
end
