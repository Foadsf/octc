% warning () as a function: the state before the change, "all", "error" and "backtrace", and the
% folders addpath and rmpath complain about.
1;
function show (s)
  for k = 1:numel (s)
    printf ('%s=%s ', s(k).identifier, s(k).state);
  end
  printf ('\n');
end

show (warning ());
s = warning ('off', 'all'); disp (size (s)); show (s(1)); show (warning ());
warning ('hidden'); lastwarn ('none'); warning ('a:b', 'hidden too'); disp (lastwarn ());
show (warning ('query', 'a:b'));
warning ('on', 'a:b'); show (warning ('query', 'a:b')); show (warning ());
warning (s); show (warning ('query', 'a:b')); disp (numel (warning ()));
warning ('on', 'all'); show (warning ());

show (warning ('off', 'my:id')); show (warning ('on', 'my:id')); show (warning ('query', 'my:id'));
show (warning ('error', 'my:id')); show (warning ('query', 'my:id'));
try
  warning ('my:id', 'value %d', 3);
catch e
  printf ('%s | %s\n', e.identifier, e.message);
end
show (warning ('off', 'backtrace')); show (warning ('on', 'backtrace')); show (warning ('query', 'backtrace'));
warning ('off', 'x:1'); warning ('off', 'x:1'); show (warning ());
try, warning ('error', 'all'); catch e, disp (e.message); end

warning ('off', 'backtrace');
lastwarn ('');
addpath ('no_such_folder'); m = lastwarn (); disp (m(1:25));
rmpath ('not_on_the_path'); disp (lastwarn ());
d = tempname (); mkdir (d); lastwarn ('');
addpath (d); disp (isempty (lastwarn ())); disp (! isempty (strfind (path (), d)));
rmpath (d); disp (isempty (lastwarn ())); disp (isempty (strfind (path (), d)));
addpath (d, '-end'); p = strsplit (path (), pathsep ()); disp (strcmp (p{end}, d)); rmpath (d);
rmdir (d);
try, addpath (3); catch e, disp (e.message); end
lastwarn ('foo'); [m, id] = lastwarn (); printf ('%s|%s\n', m, id); a = lastwarn ('bar', 'id:x'); [m, id] = lastwarn (); printf ('%s|%s|%s\n', a, m, id);
try, lastwarn (5); catch e, disp (e.message); end
