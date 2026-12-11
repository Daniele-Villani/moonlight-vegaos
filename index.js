import { AppRegistry, LogBox } from 'react-native';
import { App } from './src/App';
import { name as appName } from './app.json';


// Amazon's media package (only the video surface is used from it) trips a
// React development warning in its own player controls. Development builds
// only; release builds never show these.
LogBox.ignoreLogs(['forwardRef render functions accept exactly two parameters']);

AppRegistry.registerComponent(appName, () => App);
