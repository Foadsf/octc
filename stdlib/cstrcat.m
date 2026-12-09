function s = cstrcat (varargin)
  % concatenate character strings horizontally, keeping trailing whitespace
  if (nargin == 0)
    s = "";
  elseif (iscellstr (varargin))
    s = [varargin{:}];
  else
    error ("cstrcat: arguments must be character strings");
  end
end
