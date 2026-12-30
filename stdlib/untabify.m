function s = untabify (t, tw, dblank)
  % replace TAB characters by blanks up to the next multiple of TW columns (default 8)
  if (nargin < 1)
    error ("Octave:invalid-fun-call", ["Invalid call to untabify.  Correct usage is:\n\n" ...
           " -- STR = untabify (T)\n -- STR = untabify (T, TW)\n -- STR = untabify (T, TW, DEBLANK)"]);
  end
  if (! (ischar (t) || iscellstr (t)))
    error ("untabify: T must be a string or cellstring");
  end
  if (nargin < 2)
    tw = 8;
  end
  if (nargin < 3)
    dblank = false;
  end
  if (iscell (t))
    s = cell (size (t));
    for k = 1:numel (t)
      s{k} = __untabify__ (t{k}, double (tw));
    end
  else
    s = __untabify__ (t, double (tw));
  end
  if (dblank)
    s = deblank (s);
  end
end
function s = __untabify__ (t, tw)
  if (isempty (t))
    s = t;
    return;
  elseif (! any (t(:) == "\t"))
    s = [t, ''];
    return;
  end
  rowtext = cell (rows (t), 1);
  for i = 1:rows (t)
    line = '';
    from = 1;
    for k = find (t(i,:) == "\t")
      line = [line, t(i, from:k-1)];
      line = [line, blanks(tw - mod (numel (line), tw))];
      from = k + 1;
    end
    rowtext{i} = [line, t(i, from:end)];
  end
  s = char (rowtext);
end
