% fullfile with cell strings: one name for each element, in the shape of the cell
1;
function show (x)
  if (iscell (x))
    printf ('cell %dx%d:', rows (x), columns (x));
    for k = 1:numel (x), printf (' [%s]', strrep (x{k}, filesep (), '/')); end
    printf ('\n');
  else
    printf ('%s [%s]\n', class (x), strrep (x, filesep (), '/'));
  end
end
show (fullfile ('a', {'b', 'c'}))
show (fullfile ('a', {'b'; 'c'}))
show (fullfile (['a' filesep()], {'b', 'c'}, 'd'))
show (fullfile ({'a', 'b'}, 'c', {'d', 'e'}))
show (fullfile ('a', {'b'}))
show (fullfile ({'a'}, {'b', 'c'}))
show (fullfile ('a', '', {'b', 'c'}))
show (fullfile ('a', {'b', ''}))
show (fullfile ('a', {'b', ''}, 'c'))
show (fullfile ({'a', 'b'}, ''))
show (fullfile ('a', {}))
show (fullfile ('a', {'b', 'c'; 'd', 'e'}))
show (fullfile ('x/', '/', '/', 'y', '/', '/'))
show (fullfile ('a//b', '/c'))
show (fullfile ('', 'x', ''))
show (fullfile ())
function fails (varargin)
  try, fullfile (varargin{:}); disp ('no error'), catch e, disp (e.message), end
end
fails ({'a', 'b'}, {'c', 'd', 'e'})
fails (1, 'b')
fails ('a', {'b', 1})
