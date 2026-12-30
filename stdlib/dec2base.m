function s = dec2base (d, base, len, decimals)
  % digits of the numbers D in BASE (2 to 36, or the symbols to use), one row for each number;
  % DECIMALS digits of the fraction. Negative numbers, for which Octave 11 returns the digits of
  % another number, are an error here.
  if (nargin < 2)
    error ("Octave:invalid-fun-call", ["Invalid call to dec2base.  Correct usage is:\n\n" ...
           " -- STR = dec2base (D, BASE)\n -- STR = dec2base (D, BASE, LEN)\n" ...
           " -- STR = dec2base (D, BASE, LEN, DECIMALS)"]);
  end
  if (iscell (d))
    d = cell2mat (d);
  end
  if (! (isnumeric (d) || islogical (d)) || ! isreal (d))
    error ("dec2base: input must be real numbers");
  end
  symbols = '0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ';
  if (ischar (base) && numel (base) > 1)
    symbols = base(:).';
    if (numel (unique (symbols)) != numel (symbols))
      error ("dec2base: symbols representing digits must be unique");
    elseif (any (isspace (symbols)))
      error ("dec2base: whitespace characters are not valid symbols");
    end
    base = numel (symbols);
  elseif (! isnumeric (base) || ! isscalar (base) || ! (base >= 2 && base <= 36) || base != fix (base))
    error ("dec2base: BASE must be an integer between 2 and 36, or a string of symbols");
  end
  base = double (base);
  if (nargin < 3)
    len = 0;
  elseif (! (isnumeric (len) || islogical (len)) || ! isscalar (len) || ! (len >= 0) || len != fix (len))
    error ("dec2base: LEN must be a non-negative integer");
  end
  if (nargin < 4 || isempty (decimals))
    decimals = 0;
  elseif (! isnumeric (decimals) || ! isscalar (decimals) || decimals != fix (decimals))
    error ("dec2base: DECIMALS must be an integer");
  end
  if (isempty (d))
    error ("Octave:index-out-of-bounds", "str(_,1): out of bound 0 (dimensions are 0x0)");
  end
  d = d(:);
  if (any (d < 0) || any (! isfinite (d)))
    error ("dec2base: input must be finite non-negative numbers");
  end
  if (! isfloat (d))
    d = double (d);
  end
  whole = floor (d);
  part = d - whole;
  whole = double (whole);
  digits = zeros (numel (d), 0);
  while (any (whole))
    rest = floor (whole / base);
    digits = [whole - rest * base, digits];
    whole = rest;
  end
  if (isempty (digits) && decimals < 1)
    len = max (len, 1);
  end
  digits = [zeros(numel (d), double (len) - columns (digits)), digits];
  s = reshape (symbols(digits(:) + 1), size (digits));
  if (decimals >= 1)
    digits = zeros (numel (d), decimals);
    for k = 1:decimals
      part = part * base;
      digits(:,k) = floor (part);
      part = part - floor (part);
    end
    s = [s, repmat('.', numel (d), 1), reshape(symbols(digits(:) + 1), size (digits))];
  end
  s = char (double (s));
end
