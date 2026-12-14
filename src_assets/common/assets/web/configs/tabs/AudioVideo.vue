<script setup>
import {ref} from 'vue'
import {$tp} from '../../platform-i18n'
import PlatformLayout from '../../PlatformLayout.vue'
import AdapterNameSelector from './audiovideo/AdapterNameSelector.vue'
import DisplayOutputSelector from './audiovideo/DisplayOutputSelector.vue'
import DisplayDeviceOptions from "./audiovideo/DisplayDeviceOptions.vue";
import DisplayModesSettings from "./audiovideo/DisplayModesSettings.vue";
import Checkbox from "../../Checkbox.vue";

const props = defineProps({
  platform: String,
  config: Object,
})

const config = ref(props.config)
</script>

<template>
  <div id="audio-video" class="config-page">
    <!-- Audio Sink -->
    <div class="mb-3">
      <label for="audio_sink" class="form-label">{{ $t('config.audio_sink') }}</label>
      <input type="text" class="form-control" id="audio_sink"
             :placeholder="$tp('config.audio_sink_placeholder', 'alsa_output.pci-0000_09_00.3.analog-stereo')"
             v-model="config.audio_sink" />
      <div class="form-text">
        {{ $tp('config.audio_sink_desc') }}<br>
        <PlatformLayout :platform="platform">
          <template #windows>
            <pre>tools\audio-info.exe</pre>
          </template>
          <template #freebsd>
            <pre>pacmd list-sinks | grep "name:"</pre>
            <pre>pactl list short sinks</pre>
          </template>
          <template #linux>
            <pre>pacmd list-sinks | grep "name:"</pre>
            <pre>pactl list short sinks</pre>
          </template>
          <template #macos>
            <a href="https://github.com/mattingalls/Soundflower" target="_blank">Soundflower</a><br>
            <a href="https://github.com/ExistentialAudio/BlackHole" target="_blank">BlackHole</a>.
          </template>
        </PlatformLayout>
      </div>
    </div>


    <PlatformLayout :platform="platform">
      <template #windows>
        <!-- Virtual Sink -->
        <div class="mb-3">
          <label for="virtual_sink" class="form-label">{{ $t('config.virtual_sink') }}</label>
          <input type="text" class="form-control" id="virtual_sink" :placeholder="$t('config.virtual_sink_placeholder')"
                 v-model="config.virtual_sink" />
          <div class="form-text">{{ $t('config.virtual_sink_desc') }}</div>
        </div>

        <!-- Install Steam Audio Drivers -->
        <Checkbox class="mb-3"
                  id="install_steam_audio_drivers"
                  locale-prefix="config"
                  v-model="config.install_steam_audio_drivers"
                  default="true"
        ></Checkbox>
      </template>
    </PlatformLayout>

    <!-- Disable Audio -->
    <Checkbox class="mb-3"
              id="stream_audio"
              locale-prefix="config"
              v-model="config.stream_audio"
              default="true"
    ></Checkbox>

    <PlatformLayout :platform="platform">
      <template #windows>
        <!-- Externally Managed Audio -->
        <Checkbox class="mb-3"
                  id="external_audio"
                  locale-prefix="config"
                  v-model="config.external_audio"
                  default="false"
        ></Checkbox>
      </template>
    </PlatformLayout>

    <AdapterNameSelector
        :platform="platform"
        :config="config"
    />

    <DisplayOutputSelector
      :platform="platform"
      :config="config"
    />

    <DisplayDeviceOptions
      :platform="platform"
      :config="config"
    />

    <!-- Display Modes -->
    <DisplayModesSettings
        :platform="platform"
        :config="config"
    />

    <h2 class="mt-4">{{ $t('config.stereo_heading') }}</h2>
    <p class="form-text mb-3">{{ $t('config.stereo_heading_desc') }}</p>

    <div class="mb-3">
      <label for="stereo_mode" class="form-label">{{ $t('config.stereo_mode') }}</label>
      <select id="stereo_mode" class="form-select" v-model="config.stereo_mode">
        <option value="disabled">{{ $t('config.stereo_mode_disabled') }}</option>
        <option value="convert">{{ $t('config.stereo_mode_convert') }}</option>
        <option value="passthrough">{{ $t('config.stereo_mode_passthrough') }}</option>
      </select>
      <div class="form-text">{{ $t('config.stereo_mode_desc') }}</div>
    </div>

    <div class="mb-3">
      <label for="stereo_layout" class="form-label">{{ $t('config.stereo_layout') }}</label>
      <select id="stereo_layout" class="form-select" v-model="config.stereo_layout">
        <option value="auto">{{ $t('config.stereo_layout_auto') }}</option>
        <option value="full_sbs">{{ $t('config.stereo_layout_full_sbs') }}</option>
        <option value="half_sbs">{{ $t('config.stereo_layout_half_sbs') }}</option>
        <option value="full_tb">{{ $t('config.stereo_layout_full_tb') }}</option>
        <option value="half_tb">{{ $t('config.stereo_layout_half_tb') }}</option>
      </select>
      <div class="form-text">{{ $t('config.stereo_layout_desc') }}</div>
    </div>

    <div class="mb-3">
      <label for="stereo_depth" class="form-label">{{ $t('config.stereo_depth') }}</label>
      <input type="number" class="form-control" id="stereo_depth" min="0" max="100" placeholder="55" v-model="config.stereo_depth" />
      <div class="form-text">{{ $t('config.stereo_depth_desc') }}</div>
    </div>

    <div class="mb-3">
      <label for="stereo_convergence" class="form-label">{{ $t('config.stereo_convergence') }}</label>
      <input type="number" class="form-control" id="stereo_convergence" min="-100" max="100" placeholder="0" v-model="config.stereo_convergence" />
      <div class="form-text">{{ $t('config.stereo_convergence_desc') }}</div>
    </div>

    <Checkbox class="mb-3"
              id="stereo_swap_eyes"
              locale-prefix="config"
              v-model="config.stereo_swap_eyes"
              default="false"
    ></Checkbox>

    <Checkbox class="mb-3"
              id="stereo_invert_depth"
              locale-prefix="config"
              v-model="config.stereo_invert_depth"
              default="false"
    ></Checkbox>

    <div class="mb-3">
      <label for="stereo_depth_model" class="form-label">{{ $t('config.stereo_depth_model') }}</label>
      <input type="text" class="form-control" id="stereo_depth_model" placeholder="depth-anything-v2" v-model="config.stereo_depth_model" />
      <div class="form-text">{{ $t('config.stereo_depth_model_desc') }}</div>
    </div>

  </div>
</template>
