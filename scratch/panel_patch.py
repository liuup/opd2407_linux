import re, sys
p = sys.argv[1]; s = open(p).read()
s = s.replace('<value type="int" value="6"/>', '<value type="int" value="6"/>\n        <value type="int" value="19"/>', 1)
s = s.replace('<property name="plugins" type="empty">',
              '<property name="plugins" type="empty">\n    <property name="plugin-19" type="string" value="pulseaudio">\n'
              '      <property name="enable-keyboard-shortcuts" type="bool" value="true"/>\n    </property>', 1)
open(p, 'w').write(s)
